/* Each upload replaces its complete logical payload. Preserve every
 * result in a separate readback range before reusing the destination. */
static void cycle_control(bool cycle)
{
	enum { COUNT = 48,
		BYTES    = 1024 * 1024,
		SLOTS    = VRX_FRAMES_IN_FLIGHT };
	SDL_GPUTransferBuffer *sources[SLOTS];
	SDL_GPUFence          *pending[SLOTS] = {0};
	unsigned               buffers        = cycle ? 1 : SLOTS;
	SDL_GPUBuffer         *dest           = SDL_CreateGPUBuffer(device, &(SDL_GPUBufferCreateInfo){.size = buffers * BYTES, .usage = SDL_GPU_BUFFERUSAGE_VERTEX});
	CHECK(dest);
	for (unsigned j = 0; j < buffers; ++j) {
		sources[j] = SDL_CreateGPUTransferBuffer(device, &(SDL_GPUTransferBufferCreateInfo){.size = BYTES, .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD});
		CHECK(sources[j]);
	}
	uintptr_t addresses[COUNT];
	unsigned  unique = 0;
	for (unsigned j = 0; j < COUNT + SLOTS; ++j) {
		unsigned slot = j % SLOTS;
		if (pending[slot]) {
			CHECK(SDL_WaitForGPUFences(device, true, pending + slot, 1));
			SDL_ReleaseGPUFence(device, pending[slot]);
		}
		if (j >= COUNT)
			continue;
		SDL_GPUTransferBuffer *src    = sources[j % buffers];
		void                  *mapped = SDL_MapGPUTransferBuffer(device, src, cycle);
		CHECK(mapped);
		unsigned i = 0;
		while (i < unique && addresses[i] != (uintptr_t)mapped)
			++i;
		if (i == unique)
			addresses[unique++] = (uintptr_t)mapped;
		memset(mapped, j + 1, BYTES);
		SDL_UnmapGPUTransferBuffer(device, src);
		SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(device);
		CHECK(cmd);
		SDL_GPUCopyPass *pass = SDL_BeginGPUCopyPass(cmd);
		CHECK(pass);
		SDL_GPUBufferRegion range = {dest, (j % buffers) * BYTES, BYTES};
		SDL_UploadToGPUBuffer(pass, &(SDL_GPUTransferBufferLocation){src, 0}, &range, cycle);
		SDL_DownloadFromGPUBuffer(pass, &range, &(SDL_GPUTransferBufferLocation){download, j * BYTES});
		SDL_EndGPUCopyPass(pass);
		pending[slot] = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
		CHECK(pending[slot]);
	}
	const uint8_t *data = SDL_MapGPUTransferBuffer(device, download, false);
	CHECK(data);
	for (unsigned j = 0; j < COUNT * BYTES; ++j)
		CHECK(data[j] == j / BYTES + 1);
	SDL_UnmapGPUTransferBuffer(device, download);
	printf("cycle=%u submissions=%u bytes=%u addresses=%u\n", cycle, COUNT, BYTES, unique);
	for (unsigned j = 0; j < buffers; ++j)
		SDL_ReleaseGPUTransferBuffer(device, sources[j]);
	SDL_ReleaseGPUBuffer(device, dest);
}
