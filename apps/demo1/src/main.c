#include <SDL3/SDL.h>
#include <vrx.h>
#include <stdio.h>
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>
#include <stdalign.h>

#include "triangle_vert.h"
#include "triangle_frag.h"
#include "particles_vert.h"

typedef struct {
	float position[2];
	float color[3];
} vertex_t;

static bool create_pipelines(SDL_GPUDevice *device, SDL_Window *window, SDL_GPUGraphicsPipeline **pipelines)
{
	SDL_GPUShader          *vertex = NULL, *particles = NULL, *fragment = NULL;
	bool                    result = false;
	SDL_GPUShaderCreateInfo shader = {
	.code_size           = sizeof(triangle_vert),
	.code                = (const Uint8 *)triangle_vert,
	.entrypoint          = "main",
	.format              = SDL_GPU_SHADERFORMAT_SPIRV,
	.stage               = SDL_GPU_SHADERSTAGE_VERTEX,
	.num_storage_buffers = 2,
	.num_uniform_buffers = 1,
	};
	vertex = SDL_CreateGPUShader(device, &shader);
	if (!vertex)
		goto cleanup;
	shader.code_size           = sizeof(particles_vert);
	shader.code                = (const Uint8 *)particles_vert;
	shader.num_storage_buffers = 0;
	particles                  = SDL_CreateGPUShader(device, &shader);
	if (!particles)
		goto cleanup;
	shader.code_size           = sizeof(triangle_frag);
	shader.code                = (const Uint8 *)triangle_frag;
	shader.stage               = SDL_GPU_SHADERSTAGE_FRAGMENT;
	shader.num_uniform_buffers = 0;
	fragment                   = SDL_CreateGPUShader(device, &shader);
	if (!fragment)
		goto cleanup;
	SDL_GPUVertexBufferDescription vertex_buffer = {
	.slot       = 0,
	.pitch      = sizeof(vertex_t),
	.input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX,
	};
	SDL_GPUVertexAttribute attributes[] = {
	{.location = 0, .buffer_slot = 0, .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, .offset = offsetof(vertex_t, position)},
	{.location = 1, .buffer_slot = 0, .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, .offset = offsetof(vertex_t, color)},
	};
	SDL_GPUColorTargetDescription     color = {.format = SDL_GetGPUSwapchainTextureFormat(device, window)};
	SDL_GPUGraphicsPipelineCreateInfo info  = {
	 .vertex_shader      = vertex,
	 .fragment_shader    = fragment,
	 .vertex_input_state = {.vertex_buffer_descriptions = &vertex_buffer, .num_vertex_buffers = 1, .vertex_attributes = attributes, .num_vertex_attributes = 2},
	 .primitive_type     = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST,
	 .target_info        = {.color_target_descriptions = &color, .num_color_targets = 1},
    };
	pipelines[0] = SDL_CreateGPUGraphicsPipeline(device, &info);
	if (!pipelines[0])
		goto cleanup;
	info.vertex_shader = particles;
	pipelines[1]       = SDL_CreateGPUGraphicsPipeline(device, &info);
	result             = pipelines[1] != NULL;
cleanup:
	if (vertex)
		SDL_ReleaseGPUShader(device, vertex);
	if (particles)
		SDL_ReleaseGPUShader(device, particles);
	if (fragment)
		SDL_ReleaseGPUShader(device, fragment);
	return result;
}

static bool submit_draws(vrx_frame_t *frame, vrx_t2_sdlgpu_t *backend, bool pair)
{
	const vertex_t vertices[] = {
	{{0.0f, -0.65f}, {1.0f, 0.25f, 0.2f}},
	{{0.65f, 0.55f}, {0.2f, 0.85f, 0.45f}},
	{{-0.65f, 0.55f}, {0.25f, 0.45f, 1.0f}},
	};
	const uint16_t         indices[] = {0, 1, 2};
	vrx_gring_allocator_t *ring      = &backend->ring;
	vrx_gring_slice_t      vertex, index, transform;
	if (!vrx_gring_alloc(ring, VRX_BUFFER_VERTEX, sizeof(vertices), alignof(vertex_t), &vertex) ||
	    !vrx_gring_alloc(ring, VRX_BUFFER_INDEX, sizeof(indices), alignof(uint16_t), &index) ||
	    !vrx_transforms_alloc(&backend->transforms, pair ? 2 : 1, &transform))
		return SDL_SetError("VRX ring allocation failed");
	memcpy(vertex.cpu_ptr, vertices, sizeof(vertices));
	memcpy(index.cpu_ptr, indices, sizeof(indices));
	const float model_matrix[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
	float(*models)[16]           = transform.cpu_ptr;
	vrx_gcmd_indexed_t cmd       = {
	      .geometry = {
	      .vertices      = vertex.destination,
	      .indices       = index.destination,
	      .vertex_stride = sizeof(vertex_t),
	      .index_format  = VRX_INDEX_U16,
	      .count         = 3,
    },
	      .instance_count = 1,
	      .flags          = VRX_GCMD_INDEXED_BATCHABLE,
    };
	for (unsigned i = 0; i < (pair ? 2u : 1u); ++i) {
		memcpy(models[i], model_matrix, sizeof(model_matrix));
		if (pair) {
			models[i][0]  = 0.6f;
			models[i][12] = i ? 0.5f : -0.5f;
		}
		cmd.transforms = transform.destination;
		cmd.transforms.byte_offset += i * VRX_TRANSFORM_BYTES;
		cmd.transforms.byte_size = VRX_TRANSFORM_BYTES;
		if (!vrx_encoder_indexed(vrx_frame_encoder(frame, 0), (vrx_draw_t){.sequence = i}, &cmd))
			return SDL_SetError("VRX frame is full");
	}
	vrx_gcmd_array_t particles = {
	.model_matrix   = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1},
	.geometry       = {.vertices = cmd.geometry.vertices, .vertex_stride = sizeof(vertex_t), .count = 3},
	.instance_count = 32,
	};
	if (!vrx_encoder_array(vrx_frame_encoder(frame, 0), (vrx_draw_t){.pipeline = 1, .phase = 1}, &particles))
		return SDL_SetError("VRX frame is full");
	return true;
}

enum { WIDTH    = 800,
	HEIGHT      = 600,
	IMAGE_BYTES = WIDTH * HEIGHT * 4 };

static bool compare_image(SDL_GPUDevice *device, SDL_GPUTexture *target, SDL_GPUTransferBuffer *download,
void *reference, bool first)
{
	SDL_GPUCommandBuffer *commands = SDL_AcquireGPUCommandBuffer(device);
	if (!commands)
		return false;
	SDL_GPUCopyPass *pass = SDL_BeginGPUCopyPass(commands);
	if (!pass) {
		SDL_CancelGPUCommandBuffer(commands);
		return false;
	}
	SDL_GPUTextureRegion       source = {.texture = target, .w = WIDTH, .h = HEIGHT, .d = 1};
	SDL_GPUTextureTransferInfo dest   = {.transfer_buffer = download};
	SDL_DownloadFromGPUTexture(pass, &source, &dest);
	SDL_EndGPUCopyPass(pass);
	if (!SDL_SubmitGPUCommandBuffer(commands) || !SDL_WaitForGPUIdle(device))
		return false;
	const uint32_t *pixels = SDL_MapGPUTransferBuffer(device, download, false);
	if (!pixels)
		return false;
	bool ok = true;
	if (pixels[WIDTH * HEIGHT / 2 + WIDTH / 4] == pixels[0] ||
	    pixels[WIDTH * HEIGHT / 2 + 3 * WIDTH / 4] == pixels[0])
		ok = SDL_SetError("Missing triangle in comparison frame");
	else if (first)
		memcpy(reference, pixels, IMAGE_BYTES);
	else if (memcmp(reference, pixels, IMAGE_BYTES))
		ok = SDL_SetError("Reference and optimized pixels differ");
	SDL_UnmapGPUTransferBuffer(device, download);
	return ok;
}

static void report_frame(uint64_t frame, const vrx_t2cmd_list_t *list, uint64_t cpu_ns)
{
	const vrx_compile_stats_t *s = &list->stats;
	printf("frame=%" PRIu64 " input=%u draws=%u batches=%u instances=%" PRIu64
	       " pipelines=%u materials=%u buffers=%" PRIu64 " requests=%u copies=%u"
	       " useful_B=%" PRIu64 " transfer_B=%" PRIu64 " peak_B=%" PRIu64 " t2_B=%zu"
	       " t1_B=%" PRIu64 " gather_ns=%" PRIu64 " partition_ns=%" PRIu64 " sort_ns=%" PRIu64 " batch_ns=%" PRIu64 " resolve_ns=%" PRIu64 " validate_ns=%" PRIu64
	       " allocate_ns=%" PRIu64 " instance_ns=%" PRIu64 " copy_ns=%" PRIu64 " emit_ns=%" PRIu64 " samplers=%" PRIu64
	       " compile_ns=%" PRIu64 " cpu_ns=%" PRIu64 "\n",
	frame, s->input_draws, s->emitted_draws, s->batches, s->instances, s->pipeline_changes,
	s->material_changes, s->buffer_changes, s->requested_copies, s->emitted_copies,
	s->useful_bytes, s->transferred_bytes, s->peak_bytes, list->head,
	s->t1_bytes, s->gather_ns, s->partition_ns, s->sort_ns, s->batch_ns, s->resolve_ns, s->validate_ns, s->allocate_ns, s->instance_ns, s->copy_ns, s->emit_ns, s->sampler_changes, s->compile_ns, cpu_ns);
}

int main(int argc, char **argv)
{
	int                      frame_limit  = argc == 3 && strcmp(argv[1], "--frames") == 0 ? atoi(argv[2]) : 0;
	bool                     verify       = argc == 2 && strcmp(argv[1], "--verify") == 0;
	SDL_GPUTexture          *targets[2]   = {NULL};
	SDL_GPUTransferBuffer   *download     = NULL;
	void                    *reference    = NULL;
	int                      result       = 1;
	uint64_t                 frames       = 0;
	SDL_Window              *window       = NULL;
	SDL_GPUDevice           *device       = NULL;
	SDL_GPUGraphicsPipeline *pipelines[2] = {NULL};
	vrx_t2_sdlgpu_t          backend      = {0};
	vrx_frame_t              frame        = {0};
	vrx_t2cmd_list_t         commands;
	bool                     claimed = false;
	vrx_t2cmd_list_init(&commands);
	if (!SDL_Init(SDL_INIT_VIDEO))
		goto cleanup;
	window = SDL_CreateWindow("VRX particles", WIDTH, HEIGHT, SDL_WINDOW_RESIZABLE);
	if (!window)
		goto cleanup;
	device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, true, NULL);
	if (!device || !SDL_ClaimWindowForGPUDevice(device, window))
		goto cleanup;
	claimed                         = true;
	const vrx_frame_limits_t limits = {
	.staging_bytes = 4096,
	.vertex_bytes  = 1024,
	.index_bytes   = 512,
	.storage_bytes = 2560,
	.max_uploads   = 128,
	};
	if (!create_pipelines(device, window, pipelines) ||
	    !vrx_t2_sdlgpu_init(&backend, device, window, &limits))
		goto cleanup;
	vrx_sdlgpu_material_t material = {0};
	backend.pipelines              = pipelines;
	backend.pipeline_count         = 2;
	backend.materials              = &material;
	backend.material_count         = 1;
	if (!vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, 64, 4096})) {
		SDL_SetError("VRX frame initialization failed");
		goto cleanup;
	}
	if (verify) {
		frame_limit                     = 2;
		SDL_GPUTextureCreateInfo target = {
		.type                 = SDL_GPU_TEXTURETYPE_2D,
		.format               = SDL_GetGPUSwapchainTextureFormat(device, window),
		.usage                = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET,
		.width                = WIDTH,
		.height               = HEIGHT,
		.layer_count_or_depth = 1,
		.num_levels           = 1,
		};
		SDL_GPUTransferBufferCreateInfo transfer = {.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = IMAGE_BYTES};
		for (size_t i = 0; i < SDL_arraysize(targets); ++i) {
			targets[i] = SDL_CreateGPUTexture(device, &target);
			if (!targets[i])
				goto cleanup;
		}
		download  = SDL_CreateGPUTransferBuffer(device, &transfer);
		reference = malloc(IMAGE_BYTES);
		if (!download || !reference)
			goto cleanup;
	}
	const vrx_phase_desc_t phases[] = {{VRX_PHASE_OPAQUE}, {VRX_PHASE_STRICT}};
	const vrx_pass_desc_t  pass     = {.color = {.load = VRX_CLEAR, .store = VRX_STORE, .clear = {0.05f, 0.06f, 0.09f, 1}},
	     .phases                              = phases,
	     .phase_count                         = 2};
	const vrx_frame_desc_t desc     = {&pass, 1};
	bool                   running  = true;
	while (running) {
		SDL_Event event;
		while (SDL_PollEvent(&event)) {
			if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
				running = false;
		}
		if (!running)
			break;

		if (verify)
			backend.offscreen_target = targets[frames];
		if (!vrx_t2_sdlgpu_begin(&backend) || !vrx_frame_begin(&frame, backend.resources, &backend.transforms, &desc))
			goto cleanup;

		if (!submit_draws(&frame, &backend, verify))
			goto cleanup;

		vrx_compile_mode_t mode = verify && !frames ? VRX_COMPILE_REFERENCE : VRX_COMPILE_OPTIMIZED;
		if (!vrx_frame_compile(&frame, &commands, mode)) {
			SDL_SetError("VRX Tier 2 compilation failed");
			goto cleanup;
		}

		if (!vrx_t2_sdlgpu_submit(&backend, &commands))
			goto cleanup;

		if (frame_limit)
			report_frame(frames + 1, &commands, backend.cpu_frame_ns);
		if (verify) {
			if (commands.stats.emitted_draws != (frames ? 2u : 3u)) {
				SDL_SetError("Unexpected draw count for image comparison");
				goto cleanup;
			}
			if (!compare_image(device, targets[frames], download, reference, !frames))
				goto cleanup;
		}
		++frames;
		if (frame_limit > 0 && frames >= (uint64_t)frame_limit)
			break;
	}
	if (verify) {
		if (frames != 2) {
			SDL_SetError("Image comparison interrupted");
			goto cleanup;
		}
		printf("images=equal pixels=%u\n", WIDTH * HEIGHT);
	}
	result = 0;
cleanup:
	free(reference);
	if (result)
		fprintf(stderr, "VRX demo failed: %s\n", SDL_GetError());
	vrx_frame_fini(&frame);
	vrx_t2cmd_list_free(&commands);
	if (device) {
		if (!vrx_t2_sdlgpu_fini(&backend)) {
			fprintf(stderr, "VRX teardown failed: %s\n", SDL_GetError());
			result = 1;
		}
		if (download)
			SDL_ReleaseGPUTransferBuffer(device, download);
		for (size_t i = 0; i < SDL_arraysize(targets); ++i)
			if (targets[i])
				SDL_ReleaseGPUTexture(device, targets[i]);
		for (size_t i = 0; i < SDL_arraysize(pipelines); ++i)
			if (pipelines[i])
				SDL_ReleaseGPUGraphicsPipeline(device, pipelines[i]);
		if (claimed)
			SDL_ReleaseWindowFromGPUDevice(device, window);
		SDL_DestroyGPUDevice(device);
	}
	if (window)
		SDL_DestroyWindow(window);
	SDL_Quit();
	return result;
}
