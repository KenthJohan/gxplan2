#include "internal.h"
#include "../../resources/transient.h"
#include <string.h>
#ifdef VRX_TEST_FIRST_INDEX
#include "../first_index.h"
#endif

void vkx_transfer_barrier(VkCommandBuffer cmd)
{
	VkMemoryBarrier memory = {
	.sType         = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
	.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
	.dstAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_INDEX_READ_BIT | VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_INDIRECT_COMMAND_READ_BIT};
	vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_VERTEX_INPUT_BIT | VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT, 0, 1, &memory, 0, NULL, 0, NULL);
}

/* Scheduled copies can read earlier transfer results or replace data
 * after transfer, indirect fetch, vertex/index fetch and vertex shader reads on this queue.
 * The execution dependency covers WAR. Transfer writes also need availability
 * and visibility for RAW and WAW, including across command buffers. */
static void before_copy(VkCommandBuffer cmd)
{
	VkMemoryBarrier memory = {
	.sType         = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
	.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
	.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT};
	vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_VERTEX_INPUT_BIT | VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &memory, 0, NULL, 0, NULL);
}

static void transition(VkCommandBuffer cmd, VkImage image, VkImageLayout old, VkImageLayout next)
{
	VkPipelineStageFlags src     = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
	VkPipelineStageFlags dst     = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
	VkImageMemoryBarrier barrier = {
	.sType               = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
	.oldLayout           = old,
	.newLayout           = next,
	.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
	.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
	.image               = image,
	.subresourceRange    = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
	.srcAccessMask       = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT};
	/* A single offscreen target can still be in use by an earlier submission
	 * or readback. Each frame starts with clear/discard, never a load. */
	if (old == VK_IMAGE_LAYOUT_UNDEFINED)
		src |= VK_PIPELINE_STAGE_TRANSFER_BIT;
	if (next == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL)
		barrier.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
	else if (next == VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL) {
		dst                   = VK_PIPELINE_STAGE_TRANSFER_BIT;
		barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
	} else
		dst = VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;
	vkCmdPipelineBarrier(cmd, src, dst, 0, 0, NULL, 0, NULL, 1, &barrier);
}

static void begin_render(VkCommandBuffer cmd, vkx_image_t target, VkExtent2D extent, vrx_color_attachment_t color)
{
	static const VkAttachmentLoadOp loads[] = {
	[VRX_LOAD]         = VK_ATTACHMENT_LOAD_OP_LOAD,
	[VRX_CLEAR]        = VK_ATTACHMENT_LOAD_OP_CLEAR,
	[VRX_LOAD_DISCARD] = VK_ATTACHMENT_LOAD_OP_DONT_CARE};
	VkRenderingAttachmentInfo attachment = {
	.sType       = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
	.imageView   = target.view,
	.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
	.loadOp      = loads[color.load],
	.storeOp     = color.store == VRX_STORE ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE};
	memcpy(attachment.clearValue.color.float32, color.clear, sizeof(color.clear));
	VkRenderingInfo info = {.sType = VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea.extent = extent, .layerCount = 1, .colorAttachmentCount = 1, .pColorAttachments = &attachment};
	vkCmdBeginRendering(cmd, &info);
	VkViewport viewport = {0, (float)extent.height, (float)extent.width, -(float)extent.height, 0, 1};
	vkCmdSetViewport(cmd, 0, 1, &viewport);
	vkCmdSetScissor(cmd, 0, 1, &info.renderArea);
}

static VkBuffer buffer(const vrx_backend_t *b, vrx_buffer_handle_t handle)
{
	const vkx_buffer_t *native = vrx_registry_native(b->resources, handle);
	return native->handle;
}

/* A validated logical span can cover adjacent producer and generated
 * ranges. Resolve physical addresses only inside the selected slot. */
static bool publish(vkx_slot_t *slot, vkx_buffer_t *dst, VkBufferCopy region, vkx_route_t route)
{
	if (route == VKX_STAGING) {
		vkCmdCopyBuffer(slot->cmd, slot->staging.handle, dst->handle, 1, &region);
		return true;
	}
	if (route == VKX_COPY_LOCAL || route == VKX_COPY_DIRECT) {
		uint8_t *target = route == VKX_COPY_DIRECT ? (uint8_t *)dst->mapped + region.dstOffset : (uint8_t *)slot->local.mapped + region.srcOffset;
		memcpy(target, (uint8_t *)slot->staging.mapped + region.srcOffset, region.size);
		++slot->uploads.host_regions;
		slot->uploads.host_bytes += region.size;
	}
	if (vkx_direct(route)) {
		++slot->uploads.direct_regions;
		slot->uploads.direct_bytes += region.size;
		return false;
	}
	vkCmdCopyBuffer(slot->cmd, slot->local.handle, dst->handle, 1, &region);
	return true;
}

static bool upload_range(const vrx_backend_t *b, vkx_slot_t *slot, vrx_t2cmd_upload_buffer_t upload)
{
	const vrx_upload_plan_t *plan   = b->ring.uploads;
	vrx_buffer_slice_t       dst    = upload.destination;
	vkx_buffer_t            *native = vrx_registry_native(b->resources, dst.buffer);
	VkBufferCopy             region = {upload.source_offset, dst.byte_offset, dst.byte_size};
	vkx_placement_t          p      = ((vkx_t *)b->state)->placement;
	/* Whole-frame repacking uses the same mirrored offsets for geometry. */
	if (p.producers == VKX_COPY_LOCAL && p.records == VKX_COPY_LOCAL)
		return publish(slot, native, region, VKX_COPY_LOCAL);
	if (dst.buffer.id != plan->buffers[VRX_FRAME_STORAGE].id)
		return publish(slot, native, region, VKX_STAGING);
	uint32_t base = b->ring.frame_index * plan->limits.storage_bytes;
	uint32_t cut  = base + plan->producers.destination[VRX_FRAME_STORAGE];
	if (p.producers == p.records || dst.byte_offset + dst.byte_size <= cut)
		return publish(slot, native, region, p.producers);
	bool copied = false;
	if (dst.byte_offset < cut) {
		VkDeviceSize prefix = cut - dst.byte_offset;
		region.size         = prefix;
		copied              = publish(slot, native, region, p.producers);
		region.srcOffset += prefix;
		region.dstOffset = cut;
		region.size      = dst.byte_size - prefix;
	}
	return publish(slot, native, region, p.records) || copied;
}

bool vkx_replay(const vrx_backend_t *b, const vrx_validated_frame_t *frame, const vkx_image_t *targets)
{
#ifdef VRX_TEST_FIRST_INDEX
	vrx_index_state_t index = {0};
#endif
	vkx_t                       *s          = (vkx_t *)b->state;
	vkx_slot_t                  *slot       = &s->slots[frame->slot];
	VkCommandBuffer              cmd        = slot->cmd;
	VkPipelineLayout             layout     = VK_NULL_HANDLE;
	const vrx_transient_frame_t *transients = vrx_registry_transients(b->resources, frame->slot);
	uint32_t                     offset     = 0;
	const vrx_t2cmd_list_t      *list       = frame->list;
	bool                         copied     = false;
	vrx_buffer_handle_t          payload    = {0};
	slot->uploads                           = (vkx_upload_stats_t){0};
	for (size_t cursor = 0; cursor < list->head;) {
		const uint8_t *data = list->buffer + cursor;
		uint32_t       op;
		memcpy(&op, data, sizeof(op));
		cursor += vrx_t2_op_size(op);
		uint32_t first_index = 0;
#ifdef VRX_TEST_FIRST_INDEX
		if (op == VRX_T2OP_BIND_INDEX_BUFFER) {
			memcpy(&index.selected, data, sizeof index.selected);
			continue;
		}
		if (vrx_index_change(&index, op, &first_index))
			vkCmdBindIndexBuffer(cmd, buffer(b, index.buffer), index.offset, index.width == VRX_INDEX_U16 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32);
#endif
		switch ((vrx_t2op_t)op) {
		case VRX_T2OP_NEXT_GRAPH_GROUP:
			/* Ordered attachment access continues with the same bindings. */
			break;
		case VRX_T2OP_DISPATCH: {
			vrx_t2cmd_dispatch_t dispatch;
			memcpy(&dispatch, data, sizeof(dispatch));
			if (!vkx_dispatch(b, slot, &dispatch, offset))
				return false;
			offset += s->alignment;
			break;
		}
		case VRX_T2OP_BEGIN_COPY_PASS:
			copied = false;
			break;
		case VRX_T2OP_COPY_BUFFER: {
			vrx_t2cmd_copy_buffer_t c;
			memcpy(&c, data, sizeof(c));
			VkBufferCopy region = {c.source_offset, c.destination.byte_offset, c.destination.byte_size};
			before_copy(cmd);
			vkCmdCopyBuffer(cmd, buffer(b, c.source), buffer(b, c.destination.buffer), 1, &region);
			copied = true;
			break;
		}
		case VRX_T2OP_UPLOAD_BUFFER: {
			vrx_t2cmd_upload_buffer_t upload;
			memcpy(&upload, data, sizeof(upload));
			copied |= upload_range(b, slot, upload);
			break;
		}
		case VRX_T2OP_END_COPY_PASS:
			if (copied)
				vkx_transfer_barrier(cmd);
			break;
		case VRX_T2OP_BEGIN_GRAPH_PASS:
		case VRX_T2OP_BEGIN_RENDER_PASS: {
			vrx_t2cmd_render_pass_t pass;
			memcpy(&pass, data, sizeof(pass));
			vkx_image_t   image;
			VkExtent2D    size;
			VkImageLayout previous = pass.color.load == VRX_LOAD ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED;
			if (op == VRX_T2OP_BEGIN_GRAPH_PASS && pass.target) {
				const vkx_color_t *c = transients->bindings[pass.target - 1].native;
				image                = c->target;
				size                 = c->extent;
				if (c->alias && previous == VK_IMAGE_LAYOUT_UNDEFINED) {
					/* Availability must precede even a discarding layout transition on
					 * a different image bound to these same bytes. */
					VkMemoryBarrier memory = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
					.srcAccessMask                   = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
					.dstAccessMask                   = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT};
					vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, 1, &memory, 0, NULL, 0, NULL);
				}
			} else {
				image = targets[pass.target];
				if (!image.image) {
					cursor = vrx_skip_pass(list, cursor);
					break;
				}
				size = image.rendered ? s->windows[pass.target].chain.extent : s->context.target.extent;
			}
			transition(cmd, image.image, previous, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
			begin_render(cmd, image, size, pass.color);
			break;
		}
		case VRX_T2OP_END_RENDER_PASS:
			vkCmdEndRendering(cmd);
			break;
		case VRX_T2OP_BIND_PIPELINE: {
			vrx_t2cmd_bind_handle_t bind;
			memcpy(&bind, data, sizeof(bind));
			const vrx_vulkan_pipeline_t *p = &s->views.pipelines[bind.handle];
			layout                         = s->layouts[p->samplers];
			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, p->pipeline);
			break;
		}
		case VRX_T2OP_BIND_MATERIAL: {
			vrx_t2cmd_bind_handle_t bind;
			memcpy(&bind, data, sizeof(bind));
			if (!vkx_bind_material(s, slot, layout, bind.handle))
				return false;
			break;
		}
		case VRX_T2OP_BIND_SAMPLERS:
			/* Shared validation proved every delta. Vulkan binds the entire set. */
			break;
		case VRX_T2OP_BIND_VERTEX_STORAGE_BUFFER:
		case VRX_T2OP_BIND_INSTANCE_INDEX_BUFFER: {
			vrx_t2cmd_bind_storage_t bind;
			memcpy(&bind, data, sizeof(bind));
			if (!bind.slot)
				payload = bind.buffer;
			else {
				uint32_t key = bind.buffer.id == b->ring.uploads->buffers[VRX_FRAME_STORAGE].id ? payload.id & 255u : VRX_BUFFER_SLOTS;
				if (!vkx_bind_storage(s, slot, layout, key, buffer(b, payload), buffer(b, bind.buffer)))
					return false;
			}
			break;
		}
		case VRX_T2OP_BIND_VERTEX_BUFFER:
		case VRX_T2OP_BIND_INDEX_BUFFER: {
			vrx_t2cmd_bind_buffer_t bind;
			memcpy(&bind, data, sizeof(bind));
			VkBuffer     handle = buffer(b, bind.slice.buffer);
			VkDeviceSize start  = bind.slice.byte_offset;
			if (op == VRX_T2OP_BIND_VERTEX_BUFFER)
				vkCmdBindVertexBuffers(cmd, 0, 1, &handle, &start);
			else
				vkCmdBindIndexBuffer(cmd, handle, start, bind.element_size == VRX_INDEX_U16 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32);
			break;
		}
		case VRX_T2OP_PUSH_MODEL_MATRIX:
		case VRX_T2OP_PUSH_INSTANCE_INDEX_OFFSET:
		case VRX_T2OP_PUSH_LOGICAL_ID_OFFSET: {
			uint8_t *dst = (uint8_t *)slot->uniforms.mapped + offset;
			if (op == VRX_T2OP_PUSH_MODEL_MATRIX) {
				vrx_t2cmd_model_matrix_t push;
				memcpy(&push, data, sizeof(push));
				memcpy(dst, push.matrix, sizeof(push.matrix));
			} else {
				vrx_t2cmd_instance_index_offset_t push;
				memcpy(&push, data, sizeof(push));
				memcpy(dst, &push.index, sizeof(push.index));
			}
			vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 1, 1, &slot->uniform_set, 1, &offset);
			offset += s->alignment;
			break;
		}
		case VRX_T2OP_DRAW_INDEXED_RUN: {
			vrx_t2cmd_run_t run;
			memcpy(&run, data, sizeof run);
			VkBuffer args = buffer(b, run.fetch.buffer);
			if (run.mode == VRX_INDIRECT_COUNTED)
				vkCmdDrawIndexedIndirectCount(cmd, args, run.fetch.offset, args, run.count_offset, run.capacity, run.stride);
			else if (run.mode == VRX_INDIRECT_FIXED)
				vkCmdDrawIndexedIndirect(cmd, args, run.fetch.offset, run.capacity, run.stride);
			else
				for (uint32_t i = 0; i < run.capacity; ++i)
					vkCmdDrawIndexedIndirect(cmd, args, run.fetch.offset + i * run.stride, 1, run.stride);
			break;
		}
		case VRX_T2OP_DRAW_INDEXED_INDIRECT: {
			vrx_t2cmd_indirect_t fetch;
			memcpy(&fetch, data, sizeof fetch);
			vkCmdDrawIndexedIndirect(cmd, buffer(b, fetch.buffer), fetch.offset, 1, sizeof(VkDrawIndexedIndirectCommand));
			break;
		}
		case VRX_T2OP_DRAW_ARRAY:
		case VRX_T2OP_DRAW_INDEXED: {
			vrx_t2cmd_draw_t draw;
			memcpy(&draw, data, sizeof(draw));
			if (op == VRX_T2OP_DRAW_ARRAY)
				vkCmdDraw(cmd, draw.count, draw.instance_count, 0, 0);
			else
				vkCmdDrawIndexed(cmd, draw.count, draw.instance_count, first_index, 0, 0);
			break;
		}
		}
	}
	for (uint32_t i = 0; i < transients->count; i++) {
		const vrx_transient_binding_t *binding = transients->bindings + i;
		if (binding->exported && binding->storage.height) {
			const vkx_color_t *c = binding->native;
			transition(cmd, c->target.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
		}
	}
	for (unsigned i = 0; frame->targets >> i; ++i)
		if (targets[i].image)
			transition(cmd, targets[i].image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, targets[i].rendered ? VK_IMAGE_LAYOUT_PRESENT_SRC_KHR : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
	return true;
}
