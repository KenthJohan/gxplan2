#include "addressing.h"
#include "../vulkan_commands/recording.h"

void capture_indices(const vrx_backend_t *b, const vrx_validated_frame_t *frame, Device d, bool first_index, IndexTrace *trace)
{
	if (!first_index) {
		label(b, d.vertices, VERTEX);
		label(b, d.indices, RESIDENT_INDEX);
		label(b, b->ring.uploads->buffers[VRX_FRAME_INDEX], INDEX);
	}
	capture(b, frame, first_index);
	IndexBindings bindings = {0};
	bool          storage  = false;
	for (unsigned i = 0; i < recording.count; ++i) {
		const Call *c = recording.calls + i;
		switch (c->kind) {
		case COPY:
			CHECK(c->copy.src == STAGING && (c->copy.dst == INDEX || c->copy.dst == FRAME));
			index_upload(trace, c->copy.dst == INDEX, recording.staging, c->copy.region.srcOffset, c->copy.region.dstOffset, c->copy.region.size);
			break;
		case VERTICES_BIND:
			CHECK(c->bind.buffer == VERTEX);
			bindings.vertex_offset = c->bind.offset;
			break;
		case INDICES_BIND:
			CHECK(c->bind.buffer == INDEX || c->bind.buffer == RESIDENT_INDEX);
			CHECK(c->bind.type == VK_INDEX_TYPE_UINT16 || c->bind.type == VK_INDEX_TYPE_UINT32);
			bindings.resident     = c->bind.buffer == RESIDENT_INDEX;
			bindings.width        = c->bind.type == VK_INDEX_TYPE_UINT16 ? 2 : 4;
			bindings.index_offset = c->bind.offset;
			++trace->binds;
			break;
		case STORAGE_SET: {
			const Range *set = recording.sets[c->sets.ids[0]];
			for (unsigned j = 0; j < 2; ++j)
				CHECK(set[j].buffer == FRAME && !set[j].offset && set[j].size >= ARENA);
			storage = true;
			break;
		}
		case UNIFORM_SET: {
			Range desc = recording.sets[c->sets.ids[0]][0];
			CHECK(storage && desc.buffer == UNIFORMS && !desc.offset && desc.size == 64);
			CHECK(c->sets.dynamic <= sizeof recording.uniforms - desc.size && !(c->sets.dynamic % ALIGNMENT));
			memcpy(&bindings.base, recording.uniforms + c->sets.dynamic, sizeof bindings.base);
			break;
		}
		case DRAW:
			index_direct(trace, bindings, (vrx_indexed_arguments_t){c->draw.indexCount, c->draw.instanceCount, c->draw.firstIndex, c->draw.vertexOffset, c->draw.firstInstance});
			break;
		case INDIRECT:
			CHECK(c->indirect.arguments == FRAME && c->indirect.capacity == 1 && c->indirect.stride == ARG_STRIDE);
			index_indirect(trace, bindings, c->indirect.offset);
			break;
		case BARRIER:
		case TRANSITION:
		case BEGIN:
		case END:
		case VIEWPORT:
		case SCISSOR:
		case PIPELINE:
			break;
		default:
			CHECK(false);
		}
	}
}
