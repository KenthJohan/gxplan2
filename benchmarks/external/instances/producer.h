/* Included inside the archived explicit frame, after geometry setup.
 * 7679 is the inverse of 7919 mod 10000. Visit reservations in physical
 * order. Both validation walks read them in logical order. */
unsigned per = s->count / arrays;
for (unsigned k = 0; k < arrays; ++k) {
	vrx_gring_slice_t part;
#ifdef VRX_BITMAP
	CHECK(vrx_transforms_alloc(&backend.transforms, per, &part));
#else
	CHECK(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, per, model_layout}, &part));
#endif
	for (unsigned j = 0; j < per; ++j) {
		unsigned pos = k * per + j;
		pack_instance(s->items + (permuted ? 7679 * pos % 10000 : pos), part, j);
	}
}
uint64_t      packed  = SDL_GetTicksNS();
vrx_encoder_t encoder = vrx_frame_encoder(&frame, 0);
for (unsigned j = 0; j < s->count; ++j) {
	const Instance    *item = s->items + j;
	unsigned           mesh = item->binding.mesh;
	vrx_gcmd_indexed_t draw = {
	.geometry = {.vertices = {geometry[0].buffer, geometry[0].byte_offset + 60 * mesh, 60},
	.indices               = {geometry[1].buffer, geometry[1].byte_offset + 6 * mesh, 6},
	.vertex_stride         = 20,
	.index_format          = VRX_INDEX_U16,
	.count                 = 3},
#ifdef VRX_OWNER
	.instance_owner = item->instance_owner,
#endif
	.instances      = item->slice,
	.instance_count = 1,
	.flags          = s->batch ? VRX_GCMD_INDEXED_BATCHABLE : 0};
	draw.instances.byte_size = 64;
	CHECK(vrx_encoder_indexed(encoder, (vrx_draw_t){.sequence = j, .material = item->binding.material}, &draw));
}
