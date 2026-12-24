#include "graph.h"
#include "../../../support/rendering/vertex.h"

_Static_assert(sizeof(Vec2) == 8 && sizeof(vertex_t) == 20, "Match the storage layout in arrows.comp");

enum { OVERLAY = 1,
	SCENE,
	GENERATE };
enum { MESH_VERTICES = 1,
	MESH_INDICES,
	BODIES,
	MOTION,
	ARROWS,
	SCENE_COLOR,
	OVERLAY_COLOR };

vrx_frame_outcome_t render_frame(const Scene *scene, const Field *field, bool show_arrows)
{
	const uint32_t count = field->count;
	vrx_encoder_t  frame = vrx_graph_begin(scene->renderer, scene->target);
	if (!frame.worker)
		return VRX_FRAME_FAILED;

	const vrx_allocation_t instances = {VRX_ALLOC_INSTANCE, count, asteroid_layout};
	Asteroid              *bodies    = vrx_graph_alloc(frame, BODIES, &instances);
	if (!bodies)
		goto cancel;
	const vrx_allocation_t velocities = {VRX_ALLOC_STORAGE, count + 1, {.stride = sizeof(Vec2), .alignment = 8}};
	Vec2                  *motion     = vrx_graph_alloc(frame, MOTION, &velocities);
	if (!motion)
		goto cancel;

	motion[0] = scene->projection;
	field_extract(field, bodies, motion + 1);

	const vrx_mesh_t mesh = {MESH_VERTICES, MESH_INDICES};
	if (!vrx_graph_mesh(frame, mesh, &scene->mesh))
		goto cancel;

	// Only the active prefix of the resident buffer is produced this frame.
	const vrx_vertex_range_t arrows = {
	.buffer = scene->arrows,
	.count  = count * ARROW_VERTICES,
	.stride = sizeof(vertex_t),
	.origin = VRX_PRODUCED,
	};
	if (!vrx_graph_vertices(frame, ARROWS, &arrows))
		goto cancel;

	// Record the overlay before either producer.
	const vrx_graph_array_t overlay = {
	.id       = OVERLAY,
	.bindings = {.pipeline = scene->overlay, .material = scene->material},
	.vertices = ARROWS,
	.model    = VRX_IDENTITY_MATRIX,
	.color    = {.load = VRX_LOAD, .store = VRX_STORE, .input = SCENE_COLOR, .output = OVERLAY_COLOR},
	};
	if (!vrx_graph_draw_array(frame, &overlay))
		goto cancel;

	const vrx_graph_indexed_t asteroids = {
	.id        = SCENE,
	.bindings  = {.pipeline = scene->scene, .material = scene->material},
	.mesh      = mesh,
	.instances = BODIES,
	.color     = {
	    .load   = VRX_CLEAR,
	    .store  = VRX_STORE,
	    .clear  = {0.025f, 0.045f, 0.09f, 1.0f},
	    .output = SCENE_COLOR,
    },
	};
	if (!vrx_graph_draw_indexed(frame, &asteroids))
		goto cancel;

	const vrx_graph_dispatch_t generate = {
	.id       = GENERATE,
	.pipeline = scene->generate,
	.groups   = {(count + ARROW_THREADS - 1) / ARROW_THREADS, 1, 1},
	.reads    = {BODIES, MOTION},
	.writes   = {ARROWS},
	};
	if (!vrx_graph_dispatch(frame, &generate))
		goto cancel;

	return vrx_graph_present(frame, show_arrows ? OVERLAY_COLOR : SCENE_COLOR);
cancel:
	vrx_graph_cancel(frame);
	return VRX_FRAME_FAILED;
}
