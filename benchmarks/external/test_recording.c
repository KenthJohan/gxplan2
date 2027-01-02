/* Exercise the benchmark comparator alone. Only the graph tag and work ID
 * may differ from the explicit control. No synthetic list reaches VRX. */
#include "scene.h"
#include "../../vendor/vrx/src/rendering/vrx_t2.h"

int main(int argc, char **argv)
{
	REQUIRE(argc == 3);
	const char            *test       = argv[2];
	bool                   write      = !strcmp(test, "explicit");
	Instance               item       = {.binding.material = !strcmp(test, "input")};
	vertex_t               vertex     = {0};
	uint16_t               index      = 0;
	SceneInput             scene      = {.controls.recording = write ? EXPLICIT_PASSES : FRESH_GRAPH,
	                 .resident                               = true,
	                 .items                                  = &item,
	                 .count                                  = 1,
	                 .vertices                               = &vertex,
	                 .vertices_B                             = sizeof vertex,
	                 .indices                                = &index,
	                 .indices_B                              = sizeof index};
	uint8_t                data[4]    = {!strcmp(test, "buffer")};
	vrx_upload_request_t   request    = {.bytes = sizeof data};
	vrx_upload_plan_t      plan       = {.used.count = 1, .requests = &request};
	vrx_gring_allocator_t  ring       = {.mapped_base = data, .uploads = &plan};
	vrx_t2cmd_graph_pass_t begin      = {.pass = {
	                                     .op     = write || !strcmp(test, "opcode") ? VRX_T2OP_BEGIN_RENDER_PASS : VRX_T2OP_BEGIN_GRAPH_PASS,
	                                     .target = !strcmp(test, "target"),
	                                     .color  = {.clear = {0, 0, 0, !strcmp(test, "clear") ? 0 : 1}}},
	     .work = !strcmp(test, "work") ? 2 : 1};
	uint8_t                bytes[128] = {0};
	bytes[0]                          = !strcmp(test, "copy");
	size_t pos                        = 2 * sizeof(vrx_t2cmd_op_t) + sizeof(vrx_t2cmd_upload_buffer_t);
	size_t len                        = write ? sizeof begin.pass : sizeof begin;
	memcpy(bytes + pos, &begin, len);
	pos += len;
	vrx_t2cmd_draw_t draw = {VRX_T2OP_DRAW_INDEXED, 3, !strcmp(test, "draw") ? 2 : 1};
	memcpy(bytes + pos, &draw, sizeof draw);
	open_stream(argv[1], write);
	check_stream(&scene, &(vrx_t2cmd_list_t){.buffer = bytes, .head = pos + sizeof draw, .ring = &ring});
	close_stream();
}
