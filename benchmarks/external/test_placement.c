#include <vulkan/vulkan.h>
#include <stdlib.h>
#include <assert.h>
#include "../support/gpu/placement.h"

int main(void)
{
	PlacementAudit frame    = {0};
	VkBufferCopy   copies[] = {{0, 0, 28}, {32, 32, 68}, {128, 128, 64}};
	track_copies(&frame, 14, 1, 2, copies);
	track_copies(&frame, 7, 1, 1, copies + 2);
	track_copies(&frame, 14, 7, 1, copies);
	track_copies(&frame, 14, 1, 1, copies + 2);
	assert(frame.count == 3);
	assert(frame.pairs[0].regions == 3 && frame.pairs[0].bytes == 160);
	assert(frame.pairs[1].regions == 1 && frame.pairs[1].bytes == 64);
	assert(frame.pairs[2].regions == 1 && frame.pairs[2].bytes == 28);
	free(frame.pairs);
}
