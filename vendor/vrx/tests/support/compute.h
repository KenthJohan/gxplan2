#pragma once
#include <vrx.h>

/* The second transfer is ready before the dispatch by ID, but overwrites
 * the second word of version 3. Both copies are live through export. */
static void adjacent_updates(vrx_encoder_t e, const vrx_buffer_handle_t buffers[3], vrx_graph_dispatch_t dispatch,
vrx_buffer_slice_t output)
{
	assert(vrx_graph_buffer(e, 1, (vrx_buffer_slice_t){buffers[0], 0, 16}, VRX_IMPORTED_INITIALIZED));
	assert(vrx_graph_buffer(e, 2, (vrx_buffer_slice_t){buffers[1], 0, 16}, VRX_IMPORTED_INITIALIZED));
	assert(vrx_graph_replace(e, 3, 2) && vrx_graph_replace(e, 4, 3));
	assert(vrx_graph_buffer(e, 5, output, VRX_PRODUCED));
	assert(vrx_graph_copy(e, &(vrx_graph_copy_t){.id = 1, .source = 1, .destination = 4, .read = {8, 4}, .write = {8, 4}}));
	assert(vrx_graph_dispatch(e, &dispatch));
	assert(vrx_graph_copy(e, &(vrx_graph_copy_t){.id = 3, .source = 1, .destination = 3, .read = {4, 4}, .write = {4, 4}}));
	assert(vrx_graph_root(e, VRX_ROOT_EXPORT, 4));
}

static vrx_graph_dispatch_t read_pair(vrx_compute_handle_t pipeline)
{
	return (vrx_graph_dispatch_t){.id = 9, .pipeline = pipeline, .groups = {2, 1, 1}, .reads = {3}, .writes = {5}, .read_ranges = {{4, 8}}};
}
