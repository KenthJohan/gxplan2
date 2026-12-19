#pragma once
/* One histogram per primary recording. Preserve complete flags, including
 * extension bits. Zero flags in a known type are distinct from unknown. */
typedef struct {
	uint32_t src, dst, regions;
	uint64_t bytes;
} UploadBucket;

typedef struct {
	UploadBucket *pairs;
	unsigned      count;
} PlacementAudit;

static void track_copies(PlacementAudit *audit, uint32_t src, uint32_t dst, unsigned count, const VkBufferCopy *copies)
{
	unsigned i = 0;
	while (i < audit->count && (audit->pairs[i].src != src || audit->pairs[i].dst != dst))
		i++;
	if (i == audit->count) {
		audit->pairs = realloc(audit->pairs, ++audit->count * sizeof(UploadBucket));
		assert(audit->pairs);
		audit->pairs[i] = (UploadBucket){.src = src, .dst = dst};
	}
	UploadBucket *pair = audit->pairs + i;
	pair->regions += count;
	for (unsigned j = 0; j < count; ++j)
		pair->bytes += copies[j].size;
}
