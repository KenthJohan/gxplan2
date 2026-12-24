#include "graph.h"
#include "../../../support/rendering/example.h"
#include "../../../support/rendering/arrows.h"
#include "../../../support/rendering/asteroids_vert.h"
#include <inttypes.h>
#include <stdio.h>

enum { WIDTH = 1120,
	HEIGHT   = 700 };

static const vertex_shader_t asteroid_shader = {asteroids_vert, sizeof(asteroids_vert), asteroid_layout, true};

// Store the view in the resident vertex stream so the indexed draw and
// compute both read only the inputs named by their graph declarations.
static bool project_mesh(Scene *scene, int width, int height)
{
	float aspect = (float)width / height;
	float y      = SDL_min(1.0f, aspect / FIELD_ASPECT);
	Vec2  scale  = {y / aspect, y};
	if (scale.x == scene->projection.x && scale.y == scene->projection.y)
		return true;
	static const vertex_t vertices[] = {
	{{-0.94f, 0.25f}, {0.64f, 0.39f, 0.29f}},
	{{-0.46f, 0.89f}, {0.98f, 0.72f, 0.43f}},
	{{0.11f, 0.64f}, {0.80f, 0.43f, 0.26f}},
	{{0.69f, 0.62f}, {0.65f, 0.38f, 0.26f}},
	{{0.98f, -0.16f}, {0.39f, 0.24f, 0.24f}},
	{{0.49f, -0.76f}, {0.24f, 0.19f, 0.25f}},
	{{-0.29f, -0.91f}, {0.41f, 0.27f, 0.27f}},
	{{-0.87f, -0.56f}, {0.53f, 0.34f, 0.28f}},
	{{-0.64f, -0.04f}, {0.99f, 0.68f, 0.42f}},
	{{0.04f, 0.35f}, {1.0f, 0.87f, 0.59f}},
	{{0.32f, -0.36f}, {0.55f, 0.32f, 0.28f}},
	// A shallow crater with a lit rim on the lower edge.
	{{-0.60f, 0.28f}, {0.39f, 0.22f, 0.22f}},
	{{-0.35f, 0.47f}, {0.48f, 0.27f, 0.23f}},
	{{-0.13f, 0.26f}, {0.71f, 0.37f, 0.24f}},
	{{-0.27f, 0.04f}, {0.83f, 0.53f, 0.32f}},
	{{-0.52f, 0.07f}, {0.57f, 0.31f, 0.24f}},
	{{-0.32f, -0.06f}, {1.00f, 0.90f, 0.60f}},
	};
	projected_vertex_t mesh[SDL_arraysize(vertices)];
	for (unsigned i = 0; i < SDL_arraysize(vertices); ++i)
		mesh[i] = (projected_vertex_t){vertices[i], {scale.x, scale.y}};

	vrx_buffer_handle_t buffer;
	if (!vrx_renderer_buffer(scene->renderer, &(vrx_buffer_desc_t){sizeof(mesh), VRX_BUFFER_VERTEX, VRX_MEMORY_GPU, "Projected asteroids"}, mesh, &buffer))
		return false;
	// Already submitted frames keep their old buffer through their fences.
	if (scene->mesh.vertices.buffer.id && !vrx_renderer_release_buffer(scene->renderer, scene->mesh.vertices.buffer))
		return false;
	scene->mesh.vertices = (vrx_buffer_slice_t){.buffer = buffer, .byte_size = sizeof(mesh)};
	scene->projection    = scale;
	return true;
}

static bool scene_init(Scene *scene, SDL_Window *window, bool vulkan)
{
	const uint16_t indices[] = {
	0, 1, 8, 1, 9, 8, 1, 2, 9, 2, 3, 9, 3, 4, 9, 4, 10, 9,
	4, 5, 10, 5, 6, 10, 6, 8, 10, 6, 7, 8, 7, 0, 8, 8, 9, 10,
	11, 12, 15, 12, 13, 14, 12, 14, 15, 15, 14, 16, 14, 13, 16};
	scene->mesh = (vrx_geometry_t){
	.indices.byte_size = sizeof(indices),
	.vertex_stride     = sizeof(projected_vertex_t),
	.index_format      = VRX_INDEX_U16,
	.count             = SDL_arraysize(indices),
	};
	scene->target = (vrx_texture_view_t){.texture = vrx_texture_identity(), .mip_count = 1, .layer_count = 1, .aspects = VRX_ASPECT_COLOR};
	if (!scene->target.texture.id)
		return SDL_SetError("Cannot assign the frame color identity");
	const vrx_buffer_desc_t arrows = {
	.byte_size  = MAX_ASTEROIDS * ARROW_VERTICES * sizeof(vertex_t),
	.usage      = VRX_BUFFER_VERTEX | VRX_BUFFER_COMPUTE,
	.memory     = VRX_MEMORY_GPU,
	.debug_name = "Velocity arrows"};
	vrx_renderer_t *renderer = scene->renderer = example_renderer(window, vulkan);
	return renderer && vrx_renderer_buffer(renderer, &(vrx_buffer_desc_t){sizeof(indices), VRX_BUFFER_INDEX, VRX_MEMORY_GPU, "Asteroid indices"}, indices, &scene->mesh.indices.buffer) &&
	       vrx_renderer_buffer(renderer, &arrows, NULL, &scene->arrows) &&
	       example_pipeline(renderer, window, vulkan, &asteroid_shader, &scene->scene) &&
	       example_pipeline(renderer, window, vulkan, &array_shader, &scene->overlay) &&
	       example_material(renderer, vulkan, &scene->material) &&
	       vrx_renderer_compute_pipeline(renderer, &arrow_shader, &scene->generate);
}

static bool title(SDL_Window *window, uint32_t count, bool paused, const vrx_renderer_stats_t *stats)
{
	char text[256];
	int  n = snprintf(text, sizeof(text), "Flecs render graph | %u asteroids%s", count, paused ? " | Paused" : "");
	if (stats) {
		const vrx_compile_stats_t *plan = &stats->compile;
		snprintf(text + n, sizeof(text) - n,
		" | Groups %u declared, %u live | Draws %u recorded, %u emitted | Dispatches %u | %" PRIu64 " B%s",
		plan->declared_groups, plan->live_groups, plan->input_draws, plan->emitted_draws, plan->dispatches, plan->transferred_bytes,
		stats->outcome == VRX_FRAME_SKIPPED ? " | Skipped" : "");
	}
	return !strcmp(SDL_GetWindowTitle(window), text) || SDL_SetWindowTitle(window, text);
}

static bool run(SDL_Window *window, Scene *scene, Field *field, int frames)
{
	bool paused = false, arrows = true, inspect = false;
	int  width, height;
	if (!SDL_GetWindowSizeInPixels(window, &width, &height))
		return false;
	if (!project_mesh(scene, width, height))
		return false;
	scene->plan = scene_plan(scene);
	if (!scene->plan)
		return SDL_SetError("Cannot compile asteroid plan: %s", vrx_logical_error());
	uint64_t last = SDL_GetTicksNS();
	for (;;) {
		SDL_Event event;
		while (SDL_PollEvent(&event)) {
			if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
				return true;
			if (event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED && event.window.data1 && event.window.data2) {
				width  = event.window.data1;
				height = event.window.data2;
			}
			if (event.type != SDL_EVENT_KEY_DOWN || event.key.repeat)
				continue;
			switch (event.key.key) {
			case SDLK_ESCAPE:
				return true;
			case SDLK_SPACE:
				paused = !paused;
				break;
			case SDLK_V:
				arrows = !arrows;
				break;
			case SDLK_G:
				inspect = !inspect;
				break;
			case SDLK_PLUS:
			case SDLK_EQUALS:
			case SDLK_KP_PLUS:
				if (field->count < MAX_ASTEROIDS)
					field_resize(field, field->count + POPULATION_STEP);
				break;
			case SDLK_MINUS:
			case SDLK_KP_MINUS:
				if (field->count > POPULATION_STEP)
					field_resize(field, field->count - POPULATION_STEP);
				break;
			}
		}

		uint64_t now = SDL_GetTicksNS();
		float    dt  = (float)(now - last) * 1e-9f;
		last         = now;
		if (!paused && !ecs_progress(field->world, dt))
			return true;

		if (!project_mesh(scene, width, height) || render_frame(scene, field, arrows) == VRX_FRAME_FAILED)
			return false;
		vrx_renderer_stats_t stats;
		if (inspect)
			stats = vrx_renderer_stats(scene->renderer);
		if (!title(window, field->count, paused, inspect ? &stats : NULL))
			return false;
		if (frames && !--frames)
			return true;
	}
}

int main(int argc, char **argv)
{
	example_options_t options = {0};
	Scene             scene   = {0};
	Field             field   = {0};
	SDL_Window       *window  = NULL;
	int               result  = 1;
	if (!example_options(argc, argv, &options) || !SDL_Init(SDL_INIT_VIDEO))
		goto cleanup;
	window = SDL_CreateWindow("Flecs render graph", WIDTH, HEIGHT, SDL_WINDOW_RESIZABLE | (options.vulkan ? SDL_WINDOW_VULKAN : 0));
	if (!window || !scene_init(&scene, window, options.vulkan))
		goto cleanup;
	if (!field_init(&field)) {
		SDL_SetError("Cannot initialize the Flecs asteroid simulation");
		goto cleanup;
	}
	field_resize(&field, 96);
	result = run(window, &scene, &field, options.frames) ? 0 : 1;
cleanup:
	if (result)
		fprintf(stderr, "Flecs render graph failed: %s\n", SDL_GetError());
	if (field.query)
		ecs_query_fini(field.query);
	if (field.world)
		ecs_fini(field.world);
	vrx_plan_release(scene.plan);
	if (!vrx_renderer_destroy(scene.renderer)) {
		fprintf(stderr, "VRX teardown failed: %s\n", SDL_GetError());
		return 1;
	}
	if (window)
		SDL_DestroyWindow(window);
	SDL_Quit();
	return result;
}
