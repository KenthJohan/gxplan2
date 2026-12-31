#pragma once
#include "scene.h"

/* Only the two opaque workloads with a known mesh-to-material mapping
 * support this producer. VRX generates its own indirection records, so
 * group the matrices themselves when submitting a single packet per bin. */
unsigned bin_opaque(const SceneInput *s, Draw *draws, void *storage, bool scatter_matrices)
{
#if defined(VRX_BENCH_ELEMENTS) || defined(VRX_BENCH_GROUPING)
	uint64_t start = SDL_GetTicksNS();
#endif
	REQUIRE(s->kind == VARIED || s->kind == ROCKS);
	unsigned n              = s->count;
	unsigned counts[MESHES] = {0}, cursor[MESHES];
	bool     rocks          = s->kind == ROCKS;
	for (unsigned j = 0; j < n; j++) {
		Binding b = s->items[j].binding;
		counts[rocks ? b.mesh : b.material]++;
	}
	unsigned used = 0, offset = 0;
	for (unsigned i = 0; i < (rocks ? MESHES : MATERIALS); i++) {
		if (!counts[i])
			continue;
		cursor[i] = offset;
		/* Record offsets follow mesh order even when draws visit texture runs. */
		unsigned rank = s->controls.material_order ? (i % TEXTURES) * (MESHES / TEXTURES) + i / TEXTURES : used;
		used++;
		draws[rank] = (Draw){rocks ? i : 0, rocks ? i % TEXTURES : i, offset, counts[i]};
		offset += counts[i];
	}
#ifdef VRX_BENCH_ELEMENTS
	measuring->group = SDL_GetTicksNS() - start;
#elif defined(VRX_BENCH_GROUPING)
	uint64_t counted    = SDL_GetTicksNS();
	measuring->counting = counted - start;
#endif
	for (unsigned j = 0; j < n; j++) {
		Binding  b    = s->items[j].binding;
		unsigned dest = cursor[rocks ? b.mesh : b.material]++;
		if (scatter_matrices)
			((Matrix *)storage)[dest] = s->items[j].model;
		else
			memcpy((uint32_t *)storage + 16 * n + 4 * dest, (uint32_t[]){j * 64, 0, 0, 0}, 16);
	}
#ifdef VRX_BENCH_GROUPING
	measuring->scatter = SDL_GetTicksNS() - counted;
#endif
	if (s->controls.material_order)
		REQUIRE(used == MESHES && MESHES % TEXTURES == 0);
	return used;
}

unsigned plan_draws(const SceneInput *s, Draw *draws, void *storage)
{
	unsigned  n       = s->count;
	uint32_t *records = (uint32_t *)storage + 16 * n;
	if (s->resident && (s->kind == VARIED || s->kind == ROCKS))
		return bin_opaque(s, draws, storage, false);
	for (unsigned j = 0; j < n; j++)
		memcpy(records + 4 * j, (uint32_t[]){j * 64, 0, 0, 0}, 16);
	if (s->resident && s->batch && s->kind == MIXED) {
		unsigned unique = n / 5;
		for (unsigned i = 0; i < unique; ++i)
			draws[i] = (Draw){i + 1, 0, i, 1};
		draws[unique] = (Draw){0, 0, unique, n - unique};
		return unique + 1;
	}
	if (s->resident && s->batch && s->kind == REPEATED) {
		draws[0] = (Draw){0, 0, 0, n};
		return 1;
	}
	for (unsigned j = 0; j < n; j++) {
		Binding b = s->items[j].binding;
		draws[j]  = (Draw){b.mesh, b.material, j, 1};
	}
	return n;
}
