#pragma once
/* All observations are made after three successful submissions and a
 * drain, before any of the three slots can be recycled. */
static void read_image(vrx_output_t key, unsigned w, unsigned h, uint8_t *pixels)
{
	size_t bytes = (size_t)w * h * 4;
	if (!device) {
		test_images_t t         = images;
		t.context.target.image  = vrx_vulkan_output(key).image;
		t.context.target.extent = (VkExtent2D){w, h};
		test_download_bytes(&t, pixels, bytes);
		return;
	}
	SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(device);
	assert(cmd);
	SDL_GPUCopyPass *pass = SDL_BeginGPUCopyPass(cmd);
	assert(pass);
	SDL_DownloadFromGPUTexture(pass, &(SDL_GPUTextureRegion){.texture = vrx_sdlgpu_output(key).image, .w = w, .h = h, .d = 1},
	&(SDL_GPUTextureTransferInfo){.transfer_buffer = download});
	SDL_EndGPUCopyPass(pass);
	assert(SDL_SubmitGPUCommandBuffer(cmd) && SDL_WaitForGPUIdle(device));
	const void *data = SDL_MapGPUTransferBuffer(device, download, false);
	assert(data);
	memcpy(pixels, data, bytes);
	SDL_UnmapGPUTransferBuffer(device, download);
}

static unsigned wrap(int x, unsigned y) { return y * COLS + (x + COLS) % COLS; }

static unsigned check_view(const Scene *s, const Frame *f, const Pixel *lit, unsigned i)
{
	static uint8_t pixels[BYTES];
	unsigned       w = extent(s->width, i), h = extent(s->height, i), tile = w / 64;
	assert(tile * 36 == h);
	read_image(f->images[i], w, h, pixels);
	for (unsigned y = 0; y < h; y++) {
		unsigned row = y / tile + 2 * f->step + 4 * (i / 2);
		for (unsigned x = 0; x < w; x++) {
			unsigned        column = (i % 2 ? (w - 1 - x) : x) / tile + 3 * f->step + 8 * (i / 2);
			const uint32_t *p      = lit[row * COLS + column].v;
			unsigned        offset = (x + y + p[3]) % 8;
			const uint8_t  *actual = pixels + 4 * (y * w + x);
			if (actual[0] != p[0] + offset || actual[1] != p[1] + offset || actual[2] != p[2] + offset || actual[3] != 255) {
				fprintf(stderr, "step %u view %u at %u,%u: %u,%u,%u,%u expected %u,%u,%u,255\n",
				f->step, i, x, y, actual[0], actual[1], actual[2], actual[3], p[0] + offset, p[1] + offset, p[2] + offset);
				abort();
			}
		}
	}
	return SDL_murmur3_32(pixels, 4 * w * h, 0);
}

static void inspect(const Scene *s, const Frame *f)
{
	unsigned         slot = f->slot;
	uint32_t         h[CELLS], maps[CELLS][2] = {0};
	Pixel            lit[CELLS], blurred[CELLS];
	static Candidate expected[COUNT];
	terrain(s->cpu, f->step, h);
	// Forward project every occupied voxel into the two light planes.
	for (unsigned y = 0; y < ROWS; y++)
		for (int x = 0; x < COLS; x++)
			for (int z = 1; z <= (int)h[y * COLS + x]; z++)
				for (unsigned side = 0; side < 2; side++) {
					uint32_t *d = &maps[wrap(side ? x - z : x + z, y)][side];
					if ((int)*d < z)
						*d = z;
				}
	check_bytes(s->r, device, download, slice(s, slot, SHADOW, 0), maps);
	check_bytes(s->r, device, download, (vrx_buffer_slice_t){s->materials, 0, sizeof albedo}, albedo);
	for (unsigned i = 0; i < CELLS; i++) {
		int      x = i % COLS, z = h[i];
		unsigned a = maps[wrap(x + z, i / COLS)][0] > h[i];
		unsigned b = maps[wrap(x - z, i / COLS)][1] > h[i];
		lit[i]     = (Pixel){{albedo[i].v[0] / (1 + a), albedo[i].v[1] * (4 - a - b) / 4, albedo[i].v[2] / (1 + b), h[i]}};
	}
	check_bytes(s->r, device, download, slice(s, slot, LIGHT, 0), lit);
	if (s->post) {
		for (unsigned i = 0; i < CELLS; i++) {
			int x      = i % COLS;
			blurred[i] = lit[i];
			for (unsigned k = 0; k < 3; k++)
				blurred[i].v[k] = (lit[wrap(x - 1, i / COLS)].v[k] + 2 * lit[i].v[k] + lit[wrap(x + 1, i / COLS)].v[k]) / 4;
		}
		check_bytes(s->r, device, download, slice(s, slot, FILTER, 0), blurred);
	}
	const Pixel *result = s->post ? blurred : lit;
	for (unsigned j = 0; j < COUNT; j++) {
		unsigned        i = j / 2;
		const uint32_t *p = result[i].v;
		expected[j]       = (Candidate){{p[0], p[1], p[2], p[3], j % 2, [8] = i % COLS, [9] = i / COLS}};
	}
	check_bytes(s->r, device, download, slice(s, slot, TABLE, 0), expected);
	printf("step=%u slot=%u input=%u commands=%u terrain=%u maps=%u lit=%u table=%u", f->step, slot, f->input, f->commands, SDL_murmur3_32(h, sizeof h, 0),
	SDL_murmur3_32(maps, sizeof maps, 0), SDL_murmur3_32(lit, sizeof lit, 0), SDL_murmur3_32(expected, sizeof expected, 0));
	for (unsigned p = 0; p < s->producers; p++) {
		uint32_t              mask[2 + BLOCKS + COUNT] = {0};
		vrx_instance_record_t records[COUNT];
		unsigned              x = 3 * f->step + 8 * p, y = 2 * f->step + 4 * p, n = 0;
		mask[1] = 1 + f->step * (3 + 2 * COLS);
		// Enumerate the projected tile rectangle in world order. Only
		// the guarded prefix has defined contents.
		for (unsigned row = y; row < y + (s->readers == 2 ? 36 : 44); row++)
			for (unsigned column = x; column < x + (s->readers == 2 ? 64 : 80); column++)
				for (unsigned half = 0; half < 2; half++) {
					unsigned j           = 2 * (row * COLS + column) + half;
					mask[2 + BLOCKS + j] = ++mask[2 + j / 128];
					records[n]           = (vrx_instance_record_t){64 * j, mask[1], n, 0};
					n++;
				}
		vrx_buffer_slice_t prefix = slice(s, slot, RECORDS, p);
		prefix.byte_size          = 16 * n;
		unsigned digest           = SDL_murmur3_32(mask, sizeof mask, 0);
		if (s->hierarchical)
			for (unsigned j = 1; j < BLOCKS; j++)
				mask[2 + j] += mask[1 + j];
		check_bytes(s->r, device, download, slice(s, slot, MASK, p), mask);
		check_bytes(s->r, device, download, slice(s, slot, COMMAND, p), &(vrx_indexed_arguments_t){3, n, 0, 0, 0});
		check_bytes(s->r, device, download, slice(s, slot, FLAG, p), &(uint32_t){0});
		check_bytes(s->r, device, download, prefix, records);
		printf(" count%u=%u mask%u=%u records%u=%u", p, n, p, digest, p, SDL_murmur3_32(records, prefix.byte_size, 0));
	}
	for (unsigned i = 0; i < s->views; i++)
		printf(" image%u=%u", i, check_view(s, f, result, i));
	putchar('\n');
}
