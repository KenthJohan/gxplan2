/* Only the untimed addressing audit opens this temporary file. The SDL
 * slice process writes one workload, then both APIs compare byte for byte
 * before submission while the selected slot is still mapped. */
#include "scene.h"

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

void check_stream(const vrx_t2cmd_list_t *list)
{
	const vrx_gring_allocator_t *ring = list->ring;
	const vrx_upload_plan_t     *plan = ring->uploads;
	check_bytes(&list->head, sizeof list->head);
	check_bytes(list->buffer, list->head);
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
	printf("stream_frames=%u ", frames);
}
