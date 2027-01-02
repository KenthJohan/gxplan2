/* Untimed audits only. The SDL slice process writes one workload, then
 * both APIs compare before submission while the slot is still mapped. */
#include "scene.h"
#include "../../vendor/vrx/src/rendering/vrx_t2.h"

static FILE    *stream;
static bool     writing;
static unsigned frames;

void open_stream(const char *prefix, bool write)
{
	char path[4096];
	REQUIRE(snprintf(path, sizeof path, "%s.stream", prefix) < (int)sizeof path);
	writing = write;
	stream  = fopen(path, writing ? "wb" : "rb");
	REQUIRE(stream);
}

static void check_bytes(const void *data, size_t size)
{
	if (writing) {
		REQUIRE(fwrite(data, 1, size, stream) == size);
		return;
	}
	const uint8_t *bytes = data;
	while (size) {
		uint8_t block[65536];
		size_t  n = size < sizeof block ? size : sizeof block;
		REQUIRE(fread(block, 1, n, stream) == n && !memcmp(block, bytes, n));
		bytes += n;
		size -= n;
	}
}

#ifdef VRX_BENCH_RECORDING
/* One copy pass followed by one render group. Compare the entire prefix
 * and suffix as bytes. Only the graph pass tag and its work ID are private
 * to that recording. Never change the commands submitted to the backend. */
static void check_recording(const SceneInput *s, const vrx_t2cmd_list_t *list)
{
	if (!frames) {
		check_bytes(s->vertices, s->vertices_B);
		check_bytes(s->indices, s->indices_B);
	}
	for (unsigned j = 0; j < s->count; ++j) {
		check_bytes(&s->items[j].binding, sizeof(Binding));
		check_bytes(&s->items[j].model, sizeof(Matrix));
	}
	bool   graph  = s->controls.recording != EXPLICIT_PASSES;
	size_t prefix = 2 * sizeof(vrx_t2cmd_op_t) + (s->resident ? 1 : 3) * sizeof(vrx_t2cmd_upload_buffer_t);
	size_t bytes  = graph ? sizeof(vrx_t2cmd_graph_pass_t) : sizeof(vrx_t2cmd_render_pass_t);
	REQUIRE(list->head >= prefix + bytes);
	vrx_t2cmd_graph_pass_t begin = {0};
	memcpy(&begin, list->buffer + prefix, bytes);
	REQUIRE(begin.pass.op == (graph ? VRX_T2OP_BEGIN_GRAPH_PASS : VRX_T2OP_BEGIN_RENDER_PASS));
	REQUIRE(begin.work == (unsigned)graph && begin.pass.target == 0);
	begin.pass.op = VRX_T2OP_BEGIN_RENDER_PASS;
	size_t tail   = list->head - prefix - bytes;
	check_bytes(list->buffer, prefix);
	check_bytes(&begin.pass, sizeof begin.pass);
	check_bytes(&tail, sizeof tail);
	check_bytes(list->buffer + prefix + bytes, tail);
}
#endif

void check_stream(const SceneInput *scene, const vrx_t2cmd_list_t *list)
{
	const vrx_gring_allocator_t *ring = list->ring;
	const vrx_upload_plan_t     *plan = ring->uploads;
#ifdef VRX_BENCH_RECORDING
	check_recording(scene, list);
#else
	(void)scene;
	check_bytes(&list->head, sizeof list->head);
	check_bytes(list->buffer, list->head);
#endif
	/* Default cached staging only. Skip unused partition gaps. */
	REQUIRE(!plan->storage[ring->frame_index].producers && !plan->storage[ring->frame_index].records);
	check_bytes(&plan->used.count, sizeof plan->used.count);
	for (uint32_t j = 0; j < plan->used.count; j++) {
		const vrx_upload_request_t *r = plan->requests + j;
		check_bytes(&r->bytes, sizeof r->bytes);
		check_bytes(ring->mapped_base + r->source_offset, vrx_transfer_bytes(r->bytes));
	}
	frames++;
}

void close_stream(void)
{
	REQUIRE(writing || (fgetc(stream) == EOF && feof(stream)));
	REQUIRE(!fclose(stream));
#ifdef VRX_BENCH_RECORDING
	printf("stream_writer=%u ", writing);
#endif
	printf("stream_frames=%u ", frames);
}
