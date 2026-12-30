/* Test-only staging allocation control. The SDL double already returns
 * 256-byte alignment. Vary only the page offset of those mappings. */
#include <assert.h>
#include <stdlib.h>

void *__real_aligned_alloc(size_t alignment, size_t size);

void *__wrap_aligned_alloc(size_t alignment, size_t size)
{
	if (getenv("VRX_PROBE_PAGES")) {
		assert(alignment <= 4096 && !(4096 % alignment));
		alignment = 4096;
		size      = (size + 4095) & ~(size_t)4095;
	}
	return __real_aligned_alloc(alignment, size);
}
