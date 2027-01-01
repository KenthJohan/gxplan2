#include "backend/internal.h"
#include "recording/packet.h"
#include <stdlib.h>

vrx_capabilities_t vrx_renderer_capabilities(const vrx_renderer_t *r)
{
	return vrx_backend_capabilities(&r->backend);
}

bool vrx_renderer_destroy(vrx_renderer_t *r)
{
	if (!r)
		return true;
	if (!vrx_backend_fini(&r->backend))
		return false;
	vrx_frame_fini(&r->frame);
	vrx_t2cmd_list_free(&r->commands);
	free(r);
	return true;
}

vrx_renderer_t *vrx_renderer_open(vrx_backend_state_t *s, const vrx_renderer_desc_t *d)
{
	if ((d->mode != VRX_COMPILE_OPTIMIZED && d->mode != VRX_COMPILE_REFERENCE) ||
	    (d->executor && (!d->executor->workers || !d->executor->dispatch))) {
		s->ops->error("Invalid VRX compile mode or executor");
		s->ops->close(s);
		return NULL;
	}
	vrx_renderer_t *r = calloc(1, sizeof(*r));
	if (!r) {
		s->ops->error("VRX renderer allocation failed");
		s->ops->close(s);
		return NULL;
	}
	vrx_t2cmd_list_init(&r->commands);
	r->mode                   = d->mode;
	r->executor               = d->executor;
	vrx_frame_limits_t limits = d->limits;
	if (!limits.staging_bytes)
		limits.staging_bytes = 2048 * 1024;
	if (!limits.vertex_bytes)
		limits.vertex_bytes = 512 * 1024;
	if (!limits.index_bytes)
		limits.index_bytes = 256 * 1024;
	if (!limits.storage_bytes)
		limits.storage_bytes = 1280 * 1024;
	if (!limits.max_uploads)
		limits.max_uploads = 8192;
	vrx_encoder_desc_t enc = d->encoders;
	if (!enc.workers)
		enc.workers = 1;
	if (!enc.draws)
		enc.draws = 4096;
	if (!enc.payload_bytes)
		enc.payload_bytes = 512 * 1024;

	if (!vrx_backend_open(&r->backend, s, &limits, d->max_instances_per_draw)) {
		free(r);
		return NULL;
	}
	if (!vrx_frame_init(&r->frame, &enc)) {
		s->ops->error("Invalid or unavailable VRX worker, packet or payload budget");
		vrx_renderer_destroy(r);
		return NULL;
	}
	vrx_pool_init(&r->bindings.pipelines, s->ops->destroy_pipeline, s);
	vrx_pool_init(&r->bindings.materials, s->ops->destroy_material, s);
	r->bindings.windowed = !s->ops->offscreen(s);
	if (r->bindings.windowed) {
		uint64_t generation = vrx_next_generation();
		if (!generation) {
			s->ops->error("VRX window identity exhausted");
			vrx_renderer_destroy(r);
			return NULL;
		}
		r->bindings.windows[0].id = generation << VRX_SLOT_BITS;
	}
	r->frame.recording->renderer = r;
	r->frame.recording->bindings = s->bindings = &r->bindings;
	return r;
}

vrx_target_handle_t vrx_renderer_default_target(const vrx_renderer_t *r)
{
	return r->bindings.windows[0];
}

vrx_target_handle_t vrx_window_identity(vrx_renderer_t *r, vrx_target_handle_t *out)
{
	vrx_backend_state_t *s = r->backend.state;
	if (!out || !r->bindings.windowed || r->backend.ring.mapped_base || s->recovery != VRX_READY) {
		s->ops->error("VRX window registration requires an idle windowed renderer and output handle");
		return (vrx_target_handle_t){0};
	}
	/* Slot zero permanently denotes the factory destination. */
	for (unsigned i = 1; i < VRX_MAX_WINDOW_TARGETS; ++i) {
		if (r->bindings.windows[i].id)
			continue;
		uint64_t generation = vrx_next_generation();
		if (!generation)
			break;
		return (vrx_target_handle_t){(generation << VRX_SLOT_BITS) | i};
	}
	s->ops->error("VRX window identities exhausted (%d targets)", VRX_MAX_WINDOW_TARGETS);
	return (vrx_target_handle_t){0};
}

bool vrx_renderer_release_target(vrx_renderer_t *r, vrx_target_handle_t h)
{
	vrx_backend_state_t *s = r->backend.state;
	unsigned             i = vrx_binding_slot(h.id);
	if (!h.id || i >= VRX_MAX_WINDOW_TARGETS || r->bindings.windows[i].id != h.id ||
	    r->backend.ring.mapped_base || s->recovery != VRX_READY)
		return s->ops->error("Invalid VRX window handle or active frame");
	/* Slot fences alone do not prove that the presentation engine has finished. */
	if (!s->ops->idle(s))
		return false;
	s->ops->release_window(s, i);
	r->bindings.windows[i].id = 0;
	return true;
}

bool vrx_renderer_compute_pipeline(vrx_renderer_t *r, const vrx_compute_desc_t *desc, vrx_compute_handle_t *out)
{
	return vrx_backend_compute_pipeline(&r->backend, desc, out);
}

bool vrx_renderer_release_compute(vrx_renderer_t *r, vrx_compute_handle_t pipeline)
{
	return vrx_backend_release_compute(&r->backend, pipeline);
}

bool vrx_renderer_release_pipeline(vrx_renderer_t *r, vrx_pipeline_handle_t h)
{
	return vrx_pool_release(&r->bindings.pipelines, h.id);
}

bool vrx_renderer_release_material(vrx_renderer_t *r, vrx_material_handle_t h)
{
	return vrx_pool_release(&r->bindings.materials, h.id);
}

bool vrx_renderer_release_buffer(vrx_renderer_t *r, vrx_buffer_handle_t h)
{
	return vrx_buffer_release(r->backend.resources, h);
}

bool vrx_renderer_buffer(vrx_renderer_t *r, const vrx_buffer_desc_t *desc, const void *data, vrx_buffer_handle_t *out)
{
	vrx_resources_t     *resources = r->backend.resources;
	vrx_backend_state_t *s         = r->backend.state;
	if (!out || !desc || r->backend.ring.mapped_base || s->recovery != VRX_READY ||
	    (data && (desc->memory != VRX_MEMORY_GPU || desc->byte_size > UINT32_MAX - 3)))
		return s->ops->error("Invalid VRX persistent buffer or setup state");
	vrx_buffer_handle_t h;
	if (!vrx_buffer_create(resources, desc, &h))
		return s->ops->error("VRX buffer creation failed (%d persistent slots, check usage and size)", VRX_BUFFER_SLOTS - VRX_FRAME_ARENAS);
	if (data) {
		vrx_initial_upload_t status = s->ops->initialize(s, vrx_registry_native(resources, h), data, desc->byte_size);
		if (status != VRX_UPLOAD_COMPLETE) {
			if (status == VRX_UPLOAD_PENDING)
				s->recovery = VRX_WAIT_IDLE;
			else
				vrx_buffer_release(resources, h);
			return false;
		}
	}
	*out = h;
	return true;
}

bool vrx_renderer_table(vrx_renderer_t *r, const vrx_table_desc_t *d, const void *data, vrx_buffer_handle_t *out)
{
	if (!d || !out || !d->count || !d->generations || !d->layout.id || !vrx_pipeline_layout(d->layout) ||
	    d->layout.stride % 4 || d->count > UINT32_MAX / d->layout.stride)
		return false;
	vrx_buffer_desc_t   desc = {d->count * d->layout.stride, VRX_BUFFER_STORAGE | VRX_BUFFER_COMPUTE, VRX_MEMORY_GPU, "Resident table"};
	vrx_buffer_handle_t h;
	if (!vrx_renderer_buffer(r, &desc, data, &h))
		return false;
	if (!vrx_registry_set_table(r->backend.resources, h, d->layout, d->count, d->generations, data != NULL)) {
		vrx_renderer_release_buffer(r, h);
		return false;
	}
	*out = h;
	return true;
}

static bool begin(vrx_renderer_t *r)
{
	if (!vrx_backend_begin(&r->backend))
		return false;
	vrx_t2cmd_list_clear(&r->commands);
	return true;
}

static bool check_begin(vrx_renderer_t *r, bool ok)
{
	if (ok)
		return true;
	vrx_renderer_cancel(r);
	return r->backend.state->ops->error("VRX frame declaration, plan selection or allocation failed");
}

bool vrx_renderer_begin(vrx_renderer_t *r, const vrx_frame_desc_t *desc)
{
	return begin(r) && check_begin(r, vrx_frame_begin(&r->frame, r->backend.resources, &r->backend.ring, desc));
}

vrx_encoder_t vrx_graph_begin(vrx_renderer_t *r, vrx_texture_view_t target)
{
	if (!begin(r) || !check_begin(r, vrx_frame_begin_graph(&r->frame, r->backend.resources, &r->backend.ring, target)))
		return (vrx_encoder_t){0};
	return vrx_frame_encoder(&r->frame, 0);
}

vrx_encoder_t vrx_plan_begin(vrx_renderer_t *r, vrx_execution_plan_t *plan, uint32_t choice, vrx_texture_view_t target)
{
	if (!begin(r) || !check_begin(r, vrx_frame_begin_plan(&r->frame, r->backend.resources, &r->backend.ring, plan, choice, target)))
		return (vrx_encoder_t){0};
	return vrx_frame_encoder(&r->frame, 0);
}

static vrx_renderer_t *active_graph(vrx_encoder_t e)
{
	if (!e.worker)
		return NULL;
	vrx_recording_t *r = e.worker->owner;
	return r->graph && r->generation == e.generation && r->ring->mapped_base && r->ring->generation == e.generation ? r->renderer : NULL;
}

bool vrx_graph_cancel(vrx_encoder_t frame)
{
	vrx_renderer_t *r = active_graph(frame);
	return r && vrx_renderer_cancel(r);
}

vrx_frame_outcome_t vrx_graph_present(vrx_encoder_t frame, vrx_version_id_t color)
{
	vrx_renderer_t *r = active_graph(frame);
	if (!r || r->backend.ring.uploads->state != VRX_RECORDING)
		return VRX_FRAME_FAILED;
	if (!vrx_graph_root(frame, VRX_ROOT_PRESENT, color)) {
		vrx_renderer_cancel(r);
		return VRX_FRAME_FAILED;
	}
	vrx_renderer_end(r);
	return r->backend.outcome;
}

vrx_encoder_t vrx_renderer_encoder(vrx_renderer_t *r, size_t worker)
{
	return vrx_frame_encoder(&r->frame, worker);
}

bool vrx_renderer_alloc(vrx_renderer_t *r, const vrx_allocation_t *array, vrx_gring_slice_t *out)
{
	return vrx_gring_alloc(&r->backend.ring, array, out) ||
	       r->backend.state->ops->error("VRX reservation failed (check array, layout, storage, staging and upload budgets)");
}

bool vrx_renderer_compile(vrx_renderer_t *r)
{
	bool ok = r->executor ? vrx_frame_compile_parallel(&r->frame, &r->commands, r->mode, r->executor) :
	                        vrx_frame_compile(&r->frame, &r->commands, r->mode);
	if (!ok) {
		r->backend.outcome = VRX_FRAME_FAILED;
		if (r->frame.recording->graph && *vrx_logical_error())
			return r->backend.state->ops->error("VRX graph: %s", vrx_logical_error());
	}
	return ok || r->backend.state->ops->error("VRX compilation failed (check draw ranges, max_instances_per_draw, executor, storage, staging and upload budgets)");
}

bool vrx_renderer_submit(vrx_renderer_t *r)
{
	return vrx_backend_submit(&r->backend, &r->commands);
}

bool vrx_renderer_cancel(vrx_renderer_t *r)
{
	if (!vrx_backend_cancel(&r->backend))
		return false;
	r->backend.outcome = VRX_FRAME_FAILED;
	return true;
}

bool vrx_renderer_end(vrx_renderer_t *r)
{
	if (vrx_renderer_compile(r) && vrx_renderer_submit(r))
		return true;
	if (r->backend.ring.mapped_base)
		vrx_renderer_cancel(r);
	return false;
}

vrx_renderer_stats_t vrx_renderer_stats(vrx_renderer_t *r)
{
	return (vrx_renderer_stats_t){r->commands.stats, r->commands.head, r->backend.cpu_frame_ns, r->backend.outcome};
}

bool vrx_renderer_upload_version(const vrx_renderer_t *r, uint32_t request, vrx_version_id_t id, vrx_version_t *out)
{
	return vrx_upload_version(&r->commands, request, id, out);
}

bool vrx_renderer_material_views(const vrx_renderer_t *r, vrx_material_handle_t h, vrx_material_views_t *out)
{
	return vrx_pool_views(&r->bindings.materials, h.id, out);
}
