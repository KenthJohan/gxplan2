/* Serialize the 7H audit view of a direct command stream. The actual
 * commands are kept byte-for-byte in the current audit. Only the opcode
 * at a checked command boundary can differ in the historical view. */
#include "vrx_t2.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

int main(void)
{
	_Static_assert(VRX_T2OP_DRAW_INDEXED_INDIRECT == 18 && VRX_T2OP_DRAW_INDEXED == 19 &&
	               VRX_T2OP_DRAW_ARRAY == 20 && VRX_T2OP_NEXT_GRAPH_GROUP == 21,
	"Review the historical command audit after an opcode change");
	uint32_t op;
	size_t   count;
	while ((count = fread(&op, 1, sizeof(op), stdin))) {
		assert(count == sizeof(op));
		size_t size = vrx_t2_op_size(op);
		assert(size >= sizeof(op));
		switch (op) {
		case VRX_T2OP_DRAW_INDEXED:
			op = 18;
			break;
		case VRX_T2OP_DRAW_ARRAY:
			op = 19;
			break;
		case VRX_T2OP_NEXT_GRAPH_GROUP:
			op = 20;
			break;
		default:
			assert(op < VRX_T2OP_DRAW_INDEXED_INDIRECT);
		}
		assert(fwrite(&op, sizeof(op), 1, stdout) == 1);
		for (size_t i = sizeof(op); i < size; ++i) {
			int byte = getchar();
			assert(byte != EOF && putchar(byte) != EOF);
		}
	}
	assert(feof(stdin) && !ferror(stdin) && !fflush(stdout));
}
