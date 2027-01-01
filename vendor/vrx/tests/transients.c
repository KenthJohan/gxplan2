#include "submission.h"
#include "plan_inputs.h"
#include "../src/rendering/backend/internal.h"
#include "../src/rendering/recording/declarations.h"
#include "../src/rendering/resources/transient.h"
#include <string.h>

/* Track native allocations independently of the scheduler and registry. */
static bool     fail_image;
static unsigned images, freed;
static int      textures[64];

SDL_GPUTexture *SDLCALL SDL_CreateGPUTexture(SDL_GPUDevice *device, const SDL_GPUTextureCreateInfo *info)
{
	assert(device && info->usage == SDL_GPU_TEXTUREUSAGE_COLOR_TARGET && info->width && info->height);
	if (fail_image)
		return NULL;
	assert(images < SDL_arraysize(textures));
	return (SDL_GPUTexture *)&textures[images++];
}

void SDLCALL SDL_ReleaseGPUTexture(SDL_GPUDevice *device, SDL_GPUTexture *texture)
{
	assert(device && texture && !*(int *)texture);
	*(int *)texture = 1;
	++freed;
}

void SDLCALL SDL_CopyGPUBufferToBuffer(SDL_GPUCopyPass *pass, const SDL_GPUBufferLocation *src, const SDL_GPUBufferLocation *dst, Uint32 size, bool cycle)
{
	assert(pass && src->buffer && dst->buffer && src->buffer != dst->buffer && size && !cycle);
}

static vrx_execution_plan_t *make_plan(bool independent)
{
	vrx_version_t v[]                   = {plan_buffer(1, 1, 64, VRX_IMPORTED_INITIALIZED), plan_buffer(2, 2, 64, VRX_PRODUCED), plan_buffer(3, 2, 64, VRX_PRODUCED),
	                  plan_image(4, 4, VRX_PRODUCED), plan_image(5, 5, VRX_PRODUCED)};
	v[2].previous                       = 2;
	const vrx_plan_buffer_t rules[]     = {{.version = 1, .length_parameter = 1}, {.version = 2, .length_parameter = 1}, {.version = 3, .length_parameter = 1}};
	vrx_access_t            uses[]      = {plan_device(1, true, VRX_READ), plan_device(2, true, VRX_WRITE), plan_device(1, true, VRX_READ), plan_device(3, true, VRX_WRITE)};
	uses[2].range                       = plan_range(0, 4);
	uses[3].range                       = plan_range(4, 4);
	const vrx_attachment_t    colors[]  = {plan_color(0, 4), plan_color(0, 5)};
	const vrx_render_group_t  render[]  = {{.attachments = colors, .attachment_count = 1}, {.attachments = colors + 1, .attachment_count = 1}};
	const vrx_work_t          work[]    = {{.id = 1, .kind = VRX_WORK_COPY, .accesses = uses, .access_count = 2},
	            {.id = 2, .kind = VRX_WORK_COPY, .accesses = uses + 2, .access_count = 2}, {.id = 3, .render = render}, {.id = 4, .render = render + 1}};
	const vrx_logical_phase_t phase     = {1, VRX_PHASE_STRICT, (vrx_work_id_t[]){3, 4}, 2};
	const vrx_logical_pass_t  pass      = {1, &phase, 1};
	const vrx_root_t          roots[]   = {{VRX_ROOT_EXPORT, 3}, {VRX_ROOT_READBACK, 4}, {VRX_ROOT_PRESENT, 5}};
	const vrx_root_set_t      choices[] = {{roots, 2}, {roots, 3}, {0}};
	const vrx_transient_t     t[]       = {{.slot = 2}, {.slot = 4, .width = 64, .height = 64}};
	return vrx_plan_compile(&(vrx_graph_definition_t){.versions = v, .version_count = 5, .work = work, .work_count = 4, .buffers = rules, .buffer_count = 3, .passes = &pass, .pass_count = 1, .choices = choices, .choice_count = 3, .transients = t, .transient_count = 2, .disable_pooling = independent});
}

static vrx_backend_t       backend;
static vrx_frame_t         frame;
static vrx_t2cmd_list_t    commands;
static vrx_buffer_handle_t resident;
static vrx_output_t        image, bytes;

static vrx_encoder_t start(vrx_execution_plan_t *plan, unsigned choice, unsigned size)
{
	vrx_texture_view_t view = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	assert(vrx_backend_begin(&backend) && vrx_frame_begin_plan(&frame, backend.resources, &backend.ring, plan, choice, view));
	vrx_encoder_t e = vrx_frame_encoder(&frame, 0);
	assert(vrx_graph_buffer(e, 1, (vrx_buffer_slice_t){resident, 0, size}, VRX_IMPORTED_INITIALIZED));
	assert(vrx_plan_resize(e, 2, size, 0));
	image = vrx_plan_output(e, 4);
	bytes = vrx_plan_output(e, 2);
	return e;
}

static bool compile(void)
{
	if (!vrx_frame_compile(&frame, &commands, VRX_COMPILE_OPTIMIZED, NULL))
		return false;
	/* Both copies use two operands. The version-indexed inputs survive
	 * alias sorting and operand resolution, even when all work is culled. */
	const vrx_joined_t *s      = frame.recording->joined;
	const vrx_input_t  *inputs = (const void *)(s->operands + 2);
	assert(s->arrays[1] == inputs + 1 && s->arrays[2] == s->arrays[1] && inputs[1].id == 2);
	assert(s->arrays[3] == inputs + 3 && inputs[3].id == 4);
	assert((const unsigned char *)(inputs + 5) == (const unsigned char *)s + frame.recording->graph_capacity);
	return true;
}

static void rejected(vrx_execution_plan_t *p)
{
	unsigned before = gpu.created;
	start(p, 2, 64);
	assert(compile() && !commands.head && !commands.stats.transient.bound && gpu.created == before);
	assert(vrx_backend_submit(&backend, &commands) && backend.outcome == VRX_FRAME_EMPTY && !vrx_transient_output(image));
	for (unsigned i = 0; i < 5; i++) {
		vrx_encoder_t e = start(p, 2, i == 0 ? 4 : 64);
		if (i == 1)
			assert(vrx_plan_resize(e, 4, 65, 4));
		if (i == 2)
			assert(vrx_plan_resize(e, 2, 32, 0));
		if (i == 3)
			assert(vrx_plan_resize(e, 1, 32, 0));
		if (i == 4)
			assert(vrx_graph_buffer(e, 2, (vrx_buffer_slice_t){resident, 0, 64}, VRX_PRODUCED));
		assert(!compile() && *vrx_logical_error() && gpu.mapped);
		assert(vrx_backend_cancel(&backend));
	}
	assert(gpu.created == before);
	fail_image = true;
	start(p, 0, 16);
	assert(!compile() && gpu.mapped && !vrx_transient_output(bytes));
	fail_image = false;
	assert(compile() && !vrx_transient_output(bytes));
	assert(vrx_backend_cancel(&backend) && !vrx_transient_output(image));
	assert(gpu.created == before + 1);
}

static void cycle(vrx_execution_plan_t *p)
{
	vrx_output_t keys[3], outputs[3];
	outcome = SKIP; /* A transient-only pass must not acquire the swapchain. */
	for (unsigned i = 0; i < 3; i++) {
		start(p, 0, 16u << i);
		assert(compile() && compile());
		const vrx_transient_frame_t *s = vrx_registry_transients(backend.resources, i);
		assert(s->count == 2 && !vrx_buffer_release(backend.resources, s->bindings[0].buffer.handle));
		assert(commands.stats.transient.hits == 2 && commands.stats.transient.bound == 16384 + (16u << i));
		assert(vrx_backend_submit(&backend, &commands) && backend.outcome == VRX_FRAME_SUBMITTED);
		keys[i]    = image;
		outputs[i] = bytes;
		assert(vrx_sdlgpu_output(image).image && vrx_sdlgpu_output(bytes).buffer);
		for (unsigned j = 0; j < i; j++) {
			assert(vrx_sdlgpu_output(keys[j]).image != vrx_sdlgpu_output(image).image);
			assert(vrx_sdlgpu_output(outputs[j]).buffer != vrx_sdlgpu_output(bytes).buffer);
		}
	}
	gpu.fail_wait = true;
	assert(!vrx_backend_begin(&backend) && vrx_sdlgpu_output(keys[0]).image && !freed);
	gpu.fail_wait = false;
	start(p, 1, 32);
	assert(!vrx_sdlgpu_output(keys[0]).image && vrx_sdlgpu_output(keys[1]).image && vrx_sdlgpu_output(keys[2]).image);
	assert(compile() && commands.stats.transient.hits == 1 && commands.stats.transient.allocated == 32);
	assert(!vrx_backend_submit(&backend, &commands) && backend.outcome == VRX_FRAME_SKIPPED && !vrx_transient_output(bytes));
	assert(!freed && gpu.released == 1);
}

static void failure(vrx_execution_plan_t *p)
{
	outcome = ACQUIRE_FAILED;
	start(p, 0, 64);
	assert(compile());
	unsigned slot = backend.state->slot;
	assert(!vrx_backend_submit(&backend, &commands) && backend.state->slot == slot && !gpu.mapped);
	assert(!vrx_transient_output(bytes) && !vrx_transient_output(image));
	outcome = SUBMIT_FAILED;
	start(p, 0, 64);
	assert(compile() && !commands.stats.transient.allocated);
	unsigned releases = gpu.released;
	assert(!vrx_backend_submit(&backend, &commands) && !vrx_backend_begin(&backend));
	assert(!vrx_transient_output(bytes) && !vrx_transient_output(image));
	gpu.fail_idle = true;
	assert(!vrx_backend_fini(&backend) && gpu.released == releases && !freed);
	gpu.fail_idle = false;
}

int main(void)
{
	test_backend_init(&backend, 1024);
	resident = test_buffer(&backend, VRX_BUFFER_VERTEX, 64);
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, 2, 1024}));
	vrx_execution_plan_t *p = make_plan(false);
	assert(p);
	rejected(p);
	cycle(p);
	failure(p);
	vrx_plan_release(p);
	vrx_frame_fini(&frame);
	vrx_t2cmd_list_fini(&commands);
	assert(vrx_backend_fini(&backend) && images == freed && gpu.created == gpu.released && gpu.idle == 2);
}
