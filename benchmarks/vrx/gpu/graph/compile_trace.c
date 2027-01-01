/* Compare the portable compiler fixtures across builds. Include rejected
 * declarations and copy-only schedules that have no image to compare. */
#include <vrx.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>

extern __typeof__(vrx_frame_compile) __real_vrx_frame_compile;
bool                                 __wrap_vrx_frame_compile(vrx_frame_t *frame, vrx_t2cmd_list_t *list, vrx_compile_mode_t mode, const vrx_executor_t *executor)
{
	bool        ok   = __real_vrx_frame_compile(frame, list, mode, executor);
	const void *data = ok ? (const void *)list->buffer : (const void *)vrx_logical_error();
	size_t      size = ok ? list->head : strlen(data);
	assert(putchar(mode) != EOF && putchar(ok) != EOF);
	assert(fwrite(&size, sizeof(size), 1, stdout) == 1);
	if (size)
		assert(fwrite(data, size, 1, stdout) == 1);
	return ok;
}
