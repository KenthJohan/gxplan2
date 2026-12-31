#include "dependencies.h"

/* One queue, global memory barriers and a single offscreen image. Test
 * scopes at the actual consumer, without requiring adjacent barriers or
 * a particular number of unrelated calls between two accesses. */
typedef struct {
	VkPipelineStageFlags stage;
	VkAccessFlags        access;
	bool                 write;
} Scope;

static const Scope scopes[] = {
[COPY_READ]     = {VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT, false},
[COPY_WRITE]    = {VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, true},
[COMPUTE_READ]  = {VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT, false},
[COMPUTE_WRITE] = {VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT, true},
[VERTEX_READ]   = {VK_PIPELINE_STAGE_VERTEX_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT, false},
[INDIRECT_READ] = {VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT, VK_ACCESS_INDIRECT_COMMAND_READ_BIT, false}};

static bool stage(VkPipelineStageFlags mask, VkPipelineStageFlags required)
{
	if (required == VK_PIPELINE_STAGE_VERTEX_SHADER_BIT || required == VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT)
		required |= VK_PIPELINE_STAGE_ALL_GRAPHICS_BIT;
	return mask & (required | VK_PIPELINE_STAGE_ALL_COMMANDS_BIT);
}

static bool covers(Barrier b, Scope src, Scope dst)
{
	if (!stage(b.from, src.stage) || !stage(b.to, dst.stage))
		return false;
	/* Readers need to finish before replacement. Only previous writes
	 * need memory availability and visibility in addition to execution. */
	if (!src.write)
		return true;
	return (b.writes & (src.access | VK_ACCESS_MEMORY_WRITE_BIT)) &&
	       (b.accesses & (dst.access | (dst.write ? VK_ACCESS_MEMORY_WRITE_BIT : VK_ACCESS_MEMORY_READ_BIT)));
}

bool transition(const Barrier *b, bool readback)
{
	Scope color = {VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, true};
	if (readback)
		return b->old == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL && b->next == VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL &&
		       covers(*b, color, scopes[COPY_READ]);
	return b->old == VK_IMAGE_LAYOUT_UNDEFINED && b->next == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL &&
	       covers(*b, color, color) && covers(*b, scopes[COPY_READ], color);
}

static bool overlap(Range a, Range b)
{
	return a.buffer == b.buffer && a.offset < b.offset + b.size && b.offset < a.offset + a.size;
}

Result dependencies(const Recording *r, const History *h)
{
	for (unsigned i = 0; i < h->count; ++i) {
		Use   after = h->uses[i];
		Scope dst   = scopes[after.access];
		for (unsigned j = i; j-- > 0;) {
			Use   before = h->uses[j];
			Scope src    = scopes[before.access];
			if ((!src.write && !dst.write) || !overlap(before.range, after.range))
				continue;
			bool found = false;
			for (unsigned k = before.at + 1; k < after.at; ++k)
				if (r->calls[k].kind == BARRIER && covers(r->calls[k].barrier, src, dst)) {
					found = true;
					break;
				}
			if (!found)
				return (Result){.at = after.at, .error = !src.write ? "read before overwrite" : dst.write ? "write before overwrite" :
				                                                                                            "write before read"};
			/* A complete intervening write supersedes earlier contents.
			 * A reference upload can also cover only part of a read. */
			if (src.write && before.range.offset <= after.range.offset &&
			    before.range.offset + before.range.size >= after.range.offset + after.range.size)
				break;
		}
	}
	return (Result){0};
}
