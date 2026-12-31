/* Separate submissions for the two consumers of the 10.2 partition. */
#define _POSIX_C_SOURCE 200809L
#include <time.h>
#include "matched.h"

enum { SLOTS = 2,
	WARM     = 64,
	FRAMES   = 1024,
	INTERVAL = 8,
	STAMPS   = 4 };
static const char schedule[] = "GDGG"
                               "DDDG"
                               "GDDD"
                               "GGDG";

typedef struct {
	View                               view;
	Image                              target;
	Buffer                             counts, tokens, scratch, pixels;
	Parameters                         params;
	VkGeneratedCommandsPipelineInfoEXT fixed;
	VkGeneratedCommandsInfoEXT         info;
	VkMemoryRequirements               req;
	VkCommandBuffer                    cmds[2];
	VkFence                            complete;
	Call                              *trace;
} Slot;

typedef struct {
	Scene    scene;
	Plan     plan;
	Graphics graphics;
	bool     generated, segmented, diagnostic;
	Group   *list;
	Slot     slots[SLOTS];
} Trial;

typedef struct {
	uint64_t request, replay, recorded, submitted, wait, complete;
} Sample;

static PFN_vkCmdPreprocessGeneratedCommandsEXT preprocess;
static VkQueryPool                             queries;
static FILE                                   *samples;
static Sample                                  frames[FRAMES];

static uint64_t ns(clockid_t clock)
{
	struct timespec t;
	require(clock_gettime(clock, &t) == 0, "Clock unavailable");
	return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

static void create_slot(Trial *t, Slot *s)
{
	const uint32_t indirect = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT;
	Plan           p        = t->plan;
	Graphics       g        = t->graphics;
	View           v = s->view = open_view(t->scene, t->segmented);
	s->target                  = image(SIDE, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
	s->counts                  = t->segmented ? host(4 * p.groups, indirect) : v.raw;
	if (t->segmented)
		bind_buffer(v.compute[2][1], 1, s->counts, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);
	s->params = parameters(t->scene, v, p, t->segmented ? v.grouped.address : v.raw.address + 8, 0);
	if (t->generated) {
		s->tokens = host(p.stride * p.groups, indirect);
		bind_buffer(v.compute[3][0], 0, s->counts, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);
		bind_buffer(v.compute[3][1], 0, s->tokens, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);
		s->fixed = (VkGeneratedCommandsPipelineInfoEXT){TYPE(GENERATED_COMMANDS_PIPELINE_INFO_EXT), .pipeline = g.handles[0]};
		s->info  = (VkGeneratedCommandsInfoEXT){
        TYPE(GENERATED_COMMANDS_INFO_EXT), .pNext = g.set ? NULL : &s->fixed, .shaderStages = GRAPHICS,
		 .indirectExecutionSet = g.set, .indirectCommandsLayout = p.commands, .indirectAddress = s->tokens.address,
		 .indirectAddressSize = s->tokens.size, .maxSequenceCount = p.groups, .maxDrawCount = p.max_draws};
		s->req     = scratch_requirements(&s->info);
		s->scratch = allocate_scratch(&s->info, s->req);
	}
	if (capture) {
		s->pixels = host(4 * SIDE * SIDE, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
		if (!t->generated) {
			s->trace = calloc(p.groups, sizeof(Call));
			require(s->trace != NULL, "Cannot allocate call trace");
		}
	}
	VK(vkAllocateCommandBuffers(device, &(VkCommandBufferAllocateInfo){TYPE(COMMAND_BUFFER_ALLOCATE_INFO), .commandPool = pool, .commandBufferCount = 1u + t->generated}, s->cmds));
	VK(vkCreateFence(device, &(VkFenceCreateInfo){TYPE(FENCE_CREATE_INFO)}, NULL, &s->complete));
}

static void destroy_slot(Trial *t, Slot *s)
{
	vkDestroyFence(device, s->complete, NULL);
	vkFreeCommandBuffers(device, pool, 1u + t->generated, s->cmds);
	free(s->trace);
	release(s->pixels);
	release(s->tokens);
	release(s->scratch);
	if (t->segmented)
		release(s->counts);
	release_image(s->target);
	close_view(s->view);
}

static VkDeviceSize allocation(const Trial *t)
{
	VkDeviceSize bytes = red.allocated;
	for (unsigned i = 0; i < SLOTS; ++i) {
		const Slot *s = &t->slots[i];
		const View *v = &s->view;
		bytes += v->objects.allocated + v->camera.allocated + v->mask.allocated + v->raw.allocated + v->flags.allocated + v->records.allocated +
		         v->ranges[0].allocated + v->ranges[1].allocated + v->base.allocated + v->vertices.allocated + v->indices.allocated + v->grouped.allocated +
		         s->target.allocated + s->tokens.allocated + s->scratch.allocated;
		if (t->segmented)
			bytes += s->counts.allocated;
	}
	return bytes;
}

static void barrier(VkCommandBuffer cmd, VkPipelineStageFlags src, VkAccessFlags before, VkPipelineStageFlags dst, VkAccessFlags after)
{
	VkMemoryBarrier memory = {TYPE(MEMORY_BARRIER), .srcAccessMask = before, .dstAccessMask = after};
	vkCmdPipelineBarrier(cmd, src, dst, 0, 1, &memory, 0, NULL, 0, NULL);
}

static bool sampled(unsigned i)
{
	return i % INTERVAL == (i / INTERVAL) % SLOTS;
}

static void submit(const Trial *t, Slot *s, unsigned i, Sample *f)
{
	VkCommandBuffer          prepare = s->cmds[0], render = s->cmds[t->generated];
	VkCommandBufferBeginInfo begin = {TYPE(COMMAND_BUFFER_BEGIN_INFO), .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
	bool                     stamp = sampled(i);
	unsigned                 first = i / INTERVAL * STAMPS;
	if (!capture)
		f->request = ns(CLOCK_MONOTONIC);
	VK(vkResetFences(device, 1, &s->complete));
	VK(vkBeginCommandBuffer(prepare, &begin));
	if (stamp) {
		vkCmdResetQueryPool(prepare, queries, first, STAMPS);
		vkCmdWriteTimestamp(prepare, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, queries, first);
	}
	// Reuse follows the execution fence. Order writes against earlier
	// device reads and writes, including explicit preprocessing scratch.
	VkPipelineStageFlags writers = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
	VkAccessFlags        writes  = VK_ACCESS_SHADER_WRITE_BIT;
	if (t->generated) {
		writers |= VK_PIPELINE_STAGE_COMMAND_PREPROCESS_BIT_EXT;
		writes |= VK_ACCESS_COMMAND_PREPROCESS_WRITE_BIT_EXT;
	}
	if (capture) {
		writers |= VK_PIPELINE_STAGE_TRANSFER_BIT;
		writes |= VK_ACCESS_TRANSFER_WRITE_BIT;
	}
	barrier(prepare, writers | VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT | VK_PIPELINE_STAGE_VERTEX_SHADER_BIT, writes, writers, writes);
	produce(prepare, s->view, t->plan, t->generated ? &s->params : NULL, t->segmented);
	if (stamp)
		vkCmdWriteTimestamp(prepare, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, queries, first + 1);
	if (!capture)
		f->replay = ns(CLOCK_MONOTONIC);
	if (t->generated)
		VK(vkBeginCommandBuffer(render, &begin));
	// Match the number of timestamp writes. There is no preprocess pass.
	if (stamp && !t->generated)
		vkCmdWriteTimestamp(render, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, queries, first + 2);
	start_pass(render, s->target, s->view, t->graphics, capture != NULL);
	if (t->generated) {
		// Snapshot exactly the state used at execution. Both buffers are
		// submitted together and retire together as in the ungated 10.3 runs.
		preprocess(prepare, &s->info, render);
		barrier(prepare, VK_PIPELINE_STAGE_COMMAND_PREPROCESS_BIT_EXT, VK_ACCESS_COMMAND_PREPROCESS_WRITE_BIT_EXT,
		VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT, VK_ACCESS_INDIRECT_COMMAND_READ_BIT);
		if (stamp)
			vkCmdWriteTimestamp(prepare, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, queries, first + 2);
		VK(vkEndCommandBuffer(prepare));
		execute(render, VK_TRUE, &s->info);
	} else {
		grouped(render, t->scene, s->view, t->plan, t->graphics, s->counts,
		t->segmented ? s->view.grouped : s->view.raw, t->segmented ? 0 : 8, t->list, s->trace);
	}
	if (capture) {
		end_pass(render, s->target, s->pixels);
		barrier(render, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
		VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_HOST_BIT, VK_ACCESS_HOST_READ_BIT);
	} else
		vkCmdEndRendering(render);
	if (stamp)
		vkCmdWriteTimestamp(render, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, queries, first + 3);
	VK(vkEndCommandBuffer(render));
	if (!capture)
		f->recorded = ns(CLOCK_MONOTONIC);
	VK(vkQueueSubmit(queue, 1, &(VkSubmitInfo){TYPE(SUBMIT_INFO), .commandBufferCount = 1u + t->generated, .pCommandBuffers = s->cmds}, s->complete));
	if (!capture)
		f->submitted = ns(CLOCK_MONOTONIC);
}

static void inspect(const Trial *t, Slot *s, unsigned i)
{
	Scene     scene  = t->scene;
	Plan      p      = t->plan;
	View      v      = s->view;
	uint32_t *totals = v.raw.mapped;
	printf("scene=%u view=%u counted=%u state=%u diagnostic=%u swap=0 generated=%u frame=%u groups=%u draws=%u stride=%u",
	scene.scene, scene.view, scene.counted, p.state, t->diagnostic, t->generated, i, p.groups, p.max_draws, p.stride);
	printf(" args=%" PRIu64 " vb=%" PRIu64 " ib=%" PRIu64 " counter=%" PRIu64,
	s->params.arguments, v.vertices.address, v.indices.address, scene.counted ? s->counts.address : 0);
	printf(" scratch=%" PRIu64 " alignment=%" PRIu64 " types=%#x address=%" PRIu64 " bytes=%" PRIu64 " commands=%u records=%u\n",
	s->req.size, s->req.alignment, s->req.memoryTypeBits, s->info.preprocessAddress, s->info.preprocessSize, totals[0], totals[1]);
	if (s->trace)
		require(fwrite(s->trace, sizeof(Call), p.groups, capture) == p.groups, "Cannot save calls");
	save(v.mask, 0, v.mask.size);
	save(v.raw, 0, v.raw.size);
	save(v.flags, 0, v.flags.size);
	save(v.records, BASE * 16, (VkDeviceSize)totals[1] * 16);
	if (t->segmented) {
		save(s->counts, 0, s->counts.size);
		save(v.grouped, 0, v.grouped.size);
	}
	if (t->generated)
		save(s->tokens, 0, s->tokens.size);
	save(s->pixels, 0, s->pixels.size);
}

static void batch(Trial *t, unsigned count)
{
	for (unsigned i = 0; i < count + SLOTS; ++i) {
		Slot *s = &t->slots[i % SLOTS];
		if (i >= SLOTS) {
			Sample *f = &frames[i - SLOTS];
			if (!capture)
				f->wait = ns(CLOCK_MONOTONIC);
			VK(vkWaitForFences(device, 1, &s->complete, VK_TRUE, UINT64_MAX));
			if (capture)
				inspect(t, s, i - SLOTS);
			else
				f->complete = ns(CLOCK_MONOTONIC);
		}
		if (i < count)
			submit(t, s, i, &frames[i]);
	}
}

static void measure(Trial *t, unsigned run, uint64_t grouping)
{
	batch(t, WARM);
	uint64_t cpu = ns(CLOCK_PROCESS_CPUTIME_ID);
	batch(t, FRAMES);
	cpu = ns(CLOCK_PROCESS_CPUTIME_ID) - cpu;
	uint64_t ticks[FRAMES / INTERVAL][STAMPS];
	VK(vkGetQueryPoolResults(device, queries, 0, FRAMES / INTERVAL * STAMPS, sizeof ticks, ticks, sizeof(uint64_t), VK_QUERY_RESULT_64_BIT));
	Slot    *s     = &t->slots[0];
	uint64_t start = frames[0].request;
	printf("scene=%u view=%u counted=%u state=%u run=%u generated=%u groups=%u draws=%u grouping=%" PRIu64 " list=%zu cpu=%" PRIu64 " start=%" PRIu64 " elapsed=%" PRIu64,
	t->scene.scene, t->scene.view, t->scene.counted, t->plan.state, run, t->generated, t->plan.groups, t->plan.max_draws, grouping,
	t->generated ? 0 : t->plan.groups * sizeof(Group), cpu, start, frames[FRAMES - 1].complete - start);
	printf(" allocated=%" PRIu64 " scratch=%" PRIu64 " scratchAlloc=%" PRIu64 " tokens=%" PRIu64 " tokenAlloc=%" PRIu64 " type=%u\n",
	allocation(t), s->req.size, s->scratch.allocated, s->tokens.size, s->tokens.allocated, s->view.raw.memory_type);
	for (unsigned i = 0; i < FRAMES; ++i) {
		Sample f = frames[i];
		fprintf(samples, "%u,%u,%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64,
		run, i, f.request - start, f.replay - start, f.recorded - start, f.submitted - start, f.wait - start, f.complete - start);
		if (sampled(i)) {
			uint64_t *a = ticks[i / INTERVAL];
			fprintf(samples, ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 "\n", a[0], a[1], a[2], a[3]);
		} else
			fputs(",,,,\n", samples);
	}
	require(fflush(samples) == 0 && !ferror(samples), "Cannot save frames");
}

static void trial(Scene scene, Plan p, Graphics g, bool diagnostic, bool generated, unsigned run)
{
	Trial    t        = {.scene = scene, .plan = p, .graphics = g, .generated = generated, .segmented = scene.counted && p.groups > 1, .diagnostic = diagnostic};
	uint64_t grouping = 0;
	if (!generated) {
		t.list = malloc(sizeof(Group) * p.groups);
		require(t.list != NULL, "Cannot allocate groups");
		uint64_t start = capture ? 0 : ns(CLOCK_MONOTONIC);
		partition(scene, p, t.list);
		if (!capture)
			grouping = ns(CLOCK_MONOTONIC) - start;
	}
	for (unsigned i = 0; i < SLOTS; ++i)
		create_slot(&t, &t.slots[i]);
	if (capture)
		batch(&t, 2 * SLOTS);
	else
		measure(&t, run, grouping);
	VK(vkResetDescriptorPool(device, descriptors, 0));
	for (unsigned i = 0; i < SLOTS; ++i)
		destroy_slot(&t, &t.slots[i]);
	free(t.list);
}

static void experiment(void)
{
	require(multi_draw && first_instance && indirect_count && limits.deviceGeneratedCommandsMultiDrawIndirectCount, "Missing matched indirect controls");
	require(timestamp_bits > 0 && timestamp_bits <= 64 && timestamp_period > 0, "No queue timestamps");
	preprocess     = (PFN_vkCmdPreprocessGeneratedCommandsEXT)entry("vkCmdPreprocessGeneratedCommandsEXT");
	bool selection = (limits.supportedIndirectCommandsShaderStagesPipelineBinding & GRAPHICS) == GRAPHICS && limits.maxIndirectPipelineCount >= 2;
	printf("graphicsSet=%u uniformBase=%d dynamicStride=8 slots=%d bits=%u nsPerTick=%.9g warm=%d frames=%d interval=%d\n",
	selection, BASE, SLOTS, timestamp_bits, timestamp_period, WARM, FRAMES, INTERVAL);
	setup(SLOTS);
	VK(vkCreateQueryPool(device, &(VkQueryPoolCreateInfo){TYPE(QUERY_POOL_CREATE_INFO), .queryType = VK_QUERY_TYPE_TIMESTAMP, .queryCount = FRAMES / INTERVAL * STAMPS}, NULL, &queries));
	unsigned run = 0;
	for (unsigned diagnostic = 0; diagnostic <= (unsigned)(capture != NULL); ++diagnostic) {
		for (unsigned state = 0; state < 4; ++state) {
			if ((state & PIPELINE) && !selection)
				continue;
			Graphics g = graphics(state & PIPELINE, diagnostic);
			for (size_t i = 0; i < sizeof workloads / sizeof workloads[0]; ++i) {
				Scene scene    = workloads[i];
				scene.capacity = CANDIDATES / scene.width;
				Plan p         = plan(scene, state, true);
				for (scene.view = 0; scene.view < 2; ++scene.view) {
					const char *order = capture ? "GD" : schedule;
					for (; *order; ++order)
						trial(scene, p, g, diagnostic, *order == 'D', ++run);
				}
				destroy_layout(device, p.commands, NULL);
			}
			if (g.set)
				destroy_set(device, g.set, NULL);
			for (unsigned i = 0; i < 2; ++i)
				vkDestroyPipeline(device, g.handles[i], NULL);
		}
	}
	vkDestroyQueryPool(device, queries, NULL);
	teardown();
}

int main(int argc, char **argv)
{
	require(argc == 3 && (!strcmp(argv[1], "audit") || !strcmp(argv[1], "time")), "Usage: cost audit|time <fresh output>");
	FILE *output = fopen(argv[2], "wbx");
	require(output != NULL, "Cannot create output");
	if (!strcmp(argv[1], "audit"))
		capture = output;
	else {
		samples = output;
		fputs("run,frame,request,replay,recorded,submitted,wait,complete,top,generated,prepared,end\n", samples);
	}
	setvbuf(stdout, NULL, _IOLBF, 0);
	int result = run(experiment, capture ? CHECK_LAYOUTS : MEASURE);
	require(fclose(output) == 0, "Cannot close output");
	return result;
}
