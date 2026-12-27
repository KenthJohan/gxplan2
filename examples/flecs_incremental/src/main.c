#include "Vrx.h"
#include "../../../support/rendering/example.h"
#include <inttypes.h>
#include <stdio.h>

static ECS_TAG_DECLARE(Eye);

enum { Eyes,
	Move,
	Delete,
	Reuse,
	Cancel,
	Steps };
static const char *const actions[Steps] = {
[Eyes]   = "Replace eye material",
[Move]   = "Move to Tilted table",
[Delete] = "Delete antenna",
[Reuse]  = "Reuse slot",
[Cancel] = "Cancel replacement"};

static void antenna(ecs_world_t *world, Color color)
{
	ecs_entity_t entity = ecs_entity(world, {.name = "Antenna"});
	ecs_set(world, entity, Tile, {COLUMNS / 2, 0});
	ecs_set(world, entity, Color, {color});
}

static void robot(ecs_world_t *world)
{
	static const char pixels[] =
	".....*....."
	".....+....."
	"..+++++++.."
	".+ooooooo+."
	"+o.xx.xx.o+"
	"+o.xx.xx.o+"
	".o..---..o."
	"..ooooooo.."
	"..++...++..";
	_Static_assert(sizeof(pixels) == COLUMNS * ROWS + 1, "One tile per cell");
	static const Color colors[] = {['.'] = Night, ['+'] = Steel, ['o'] = Ocean, ['-'] = Mint, ['x'] = Gold};
	for (uint32_t i = 0; i < COLUMNS * ROWS; i++) {
		unsigned char pixel = pixels[i];
		if (pixel == '*') {
			antenna(world, Gold);
			continue;
		}
		ecs_entity_t entity = ecs_new(world);
		ecs_set(world, entity, Tile, {i % COLUMNS, i / COLUMNS});
		ecs_set(world, entity, Color, {colors[pixel]});
		if (pixel == 'x')
			ecs_add(world, entity, Eye);
	}
}

static void recolor_eyes(ecs_world_t *world)
{
	ecs_iter_t it = ecs_each_id(world, Eye);
	while (ecs_each_next(&it)) {
		for (int i = 0; i < it.count; i++) {
			ecs_entity_t entity = it.entities[i];
			Color        color  = *ecs_get(world, entity, Color);
			ecs_set(world, entity, Color, {color == Mint ? Gold : Mint});
		}
	}
}

static bool advance(ecs_world_t *world, unsigned action, bool full)
{
	if (action == Cancel)
		return cancel_replacement(world, ecs_lookup(world, "Antenna"), Gold);
	if (!begin_edit(world, full))
		return false;
	switch (action) {
	case Eyes:
		recolor_eyes(world);
		break;
	case Move:
		ecs_add(world, ecs_lookup(world, "Antenna"), Tilted);
		break;
	case Delete:
		ecs_delete(world, ecs_lookup(world, "Antenna"));
		break;
	case Reuse:
		antenna(world, Coral);
		break;
	}
	return publish_edit(world);
}

// The shared shader takes color from the vertex stream. Keep each paint's
// vertices and material alive while either revision could select that key.
static bool palette_init(VrxRender *d, SDL_Window *window, bool vulkan)
{
	static const float rgb[PaletteSize][3] = {
	[Night] = {0.09f, 0.13f, 0.21f},
	[Steel] = {0.51f, 0.76f, 0.94f},
	[Ocean] = {0.16f, 0.43f, 0.72f},
	[Mint]  = {0.23f, 1.0f, 0.78f},
	[Gold]  = {1.0f, 0.71f, 0.19f},
	[Coral] = {1.0f, 0.32f, 0.34f}};
	const uint16_t      indices[] = {0, 1, 2, 0, 2, 3};
	vrx_buffer_handle_t index;
	if (!example_pipeline(d->renderer, window, vulkan, &triangle_shader, &d->pipeline) ||
	    !vrx_renderer_buffer(d->renderer, &(vrx_buffer_desc_t){sizeof(indices), VRX_BUFFER_INDEX, VRX_MEMORY_GPU, "Tile indices"}, indices, &index))
		return false;

	for (Color key = Night; key < PaletteSize; key++) {
		Paint   *paint      = &d->palette[key];
		vertex_t vertices[] = {
		{.position = {-0.46f, 0.46f}}, {.position = {0.46f, 0.46f}},
		{.position = {0.46f, -0.46f}}, {.position = {-0.46f, -0.46f}}};
		for (unsigned i = 0; i < 4; i++) {
			for (unsigned c = 0; c < 3; c++)
				vertices[i].color[c] = rgb[key][c] * (i < 2 ? 1.0f : 0.76f);
		}
		paint->tile = (vrx_geometry_t){
		.vertices.byte_size = sizeof(vertices),
		.indices            = {index, 0, sizeof(indices)},
		.vertex_stride      = sizeof(vertex_t),
		.index_format       = VRX_INDEX_U16,
		.count              = SDL_arraysize(indices)};
		if (!example_material(d->renderer, vulkan, &paint->material) ||
		    !vrx_renderer_buffer(d->renderer, &(vrx_buffer_desc_t){sizeof(vertices), VRX_BUFFER_VERTEX, VRX_MEMORY_GPU, "Painted tile"}, vertices, &paint->tile.vertices.buffer))
			return false;
	}
	return true;
}

static bool title(SDL_Window *window, ecs_world_t *world, unsigned action, bool full, bool paused, vrx_renderer_stats_t stats)
{
	const VrxRender *render            = ecs_singleton_get(world, VrxRender);
	ecs_entity_t     entity            = ecs_lookup(world, "Antenna");
	uint64_t         generation        = entity ? ecs_get(world, entity, VrxElement)->generation : 0;
	char             ranges[6 * SLOTS] = {0};
	int              n                 = 0;
	for (uint32_t first = 0; first < SLOTS;) {
		vrx_elements_t run = vrx_elements_changed(render->current, first);
		if (!run.count)
			break;
		first = run.first + run.count;
		n += snprintf(ranges + n, sizeof(ranges) - n, " %u", run.first);
		if (run.count > 1)
			n += snprintf(ranges + n, sizeof(ranges) - n, "-%u", first - 1);
	}
	char text[sizeof(ranges) + 256];
	snprintf(text, sizeof(text),
	"Previous %u | Current %u | %s | Slot %u gen %" PRIu64 " | CPU writes%s | Upload %" PRIu64 " B%s | Next %s%s",
	render->revision - 1, render->revision, actions[action], COLUMNS / 2, generation,
	n ? ranges : " none", stats.compile.transferred_bytes, stats.outcome == VRX_FRAME_SKIPPED ? " (skipped)" : "",
	full ? "full" : "incremental", paused ? " (paused)" : "");
	return !strcmp(SDL_GetWindowTitle(window), text) || SDL_SetWindowTitle(window, text);
}

int main(int argc, char **argv)
{
	example_options_t options = {0};
	bool              full    = false;
	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--full")) {
			full = true;
			memmove(argv + i, argv + i + 1, (argc - i) * sizeof(*argv));
			argc--;
			break;
		}
	}

	ecs_world_t *world = ecs_init();
	ECS_IMPORT(world, Tiles);
	ECS_IMPORT(world, Vrx);
	ECS_TAG_DEFINE(world, Eye);

	int             result   = 1;
	SDL_Window     *window   = NULL;
	vrx_renderer_t *renderer = NULL;
	if (!example_options(argc, argv, &options) || !SDL_Init(SDL_INIT_VIDEO))
		goto cleanup;
	window = SDL_CreateWindow("Flecs revisions", 2 * (COLUMNS + 2) * 40, (ROWS + 2) * 40, options.vulkan ? SDL_WINDOW_VULKAN : 0);
	if (!window)
		goto cleanup;
	renderer = example_renderer(window, options.vulkan);
	ecs_singleton_set(world, VrxRender, {.renderer = renderer});
	VrxRender *render = ecs_singleton_get_mut(world, VrxRender);
	if (!renderer || !palette_init(render, window, options.vulkan))
		goto cleanup;
	if (!begin_edit(world, false)) {
		SDL_SetError("Cannot create the tile table");
		goto cleanup;
	}
	robot(world);
	if (!publish_edit(world)) {
		SDL_SetError("Cannot publish the initial tile table");
		goto cleanup;
	}

	const vrx_phase_desc_t phase = {VRX_PHASE_OPAQUE};
	const vrx_pass_desc_t  pass  = {
	  .color       = {.load = VRX_CLEAR, .store = VRX_STORE, .clear = {0.028f, 0.046f, 0.085f, 1}},
	  .phases      = &phase,
	  .phase_count = 1};
	unsigned action = Steps - 1;
	bool     paused = false, step = true;
	uint64_t next = 0;
	for (;;) {
		SDL_Event event;
		while (SDL_PollEvent(&event)) {
			if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
				goto done;
			if (event.type != SDL_EVENT_KEY_DOWN || event.key.repeat)
				continue;
			switch (event.key.key) {
			case SDLK_ESCAPE:
				goto done;
			case SDLK_SPACE:
				paused = !paused;
				break;
			case SDLK_RIGHT:
				paused = step = true;
				break;
			case SDLK_F:
				full = !full;
				break;
			}
		}
		uint64_t now = SDL_GetTicks();
		if (step || (!paused && now >= next)) {
			action = (action + 1) % Steps;
			if (!advance(world, action, full)) {
				SDL_SetError("Tile edit failed during %s", actions[action]);
				goto cleanup;
			}
			next = now + 2400;
		}

		if (!vrx_renderer_begin(renderer, &(vrx_frame_desc_t){&pass, 1}))
			goto cleanup;
		ecs_singleton_get_mut(world, VrxRender)->encoder = vrx_renderer_encoder(renderer, 0);
		bool        running                              = ecs_progress(world, 0);
		const char *error                                = ecs_singleton_get(world, VrxRender)->error;
		if (error || !running) {
			vrx_renderer_cancel(renderer);
			if (error) {
				SDL_SetError("%s", error);
				goto cleanup;
			}
			break;
		}
		bool                 submitted = vrx_renderer_end(renderer);
		vrx_renderer_stats_t stats     = vrx_renderer_stats(renderer);
		if (!submitted && stats.outcome != VRX_FRAME_SKIPPED)
			goto cleanup;
		if (!title(window, world, action, full, paused, stats))
			goto cleanup;
		if (options.frames && !--options.frames)
			break;
		step = options.frames > 0;
	}
done:
	result = 0;
cleanup:
	if (result)
		fprintf(stderr, "Flecs revisions failed: %s\n", SDL_GetError());
	ecs_fini(world);
	if (!vrx_renderer_destroy(renderer)) {
		fprintf(stderr, "VRX teardown failed: %s\n", SDL_GetError());
		return 1;
	}
	if (window)
		SDL_DestroyWindow(window);
	SDL_Quit();
	return result;
}
