/* One coordinator, no per-packet clocks. The two dependency callbacks also
 * run during cold plan setup, outside any frame observation. */
#include "scene.h"
#include "../../vendor/vrx/src/rendering/compiler/execution.h"
#include "../../vendor/vrx/src/rendering/recording/declarations.h"
#include "../../vendor/vrx/src/rendering/constraints/internal.h"

extern __typeof__(vrx_expand_recording) __real_vrx_expand_recording;
vrx_logical_t                          *__wrap_vrx_expand_recording(const vrx_joined_t *joined)
{
	uint64_t       start   = SDL_GetTicksNS();
	vrx_logical_t *logical = __real_vrx_expand_recording(joined);
	REQUIRE(!measuring->expand);
	measuring->expand = SDL_GetTicksNS() - start;
	return logical;
}

extern __typeof__(vrx_build_compact_schedule) __real_vrx_build_compact_schedule;
vrx_execution_t                              *__wrap_vrx_build_compact_schedule(const vrx_logical_t *logical)
{
	uint64_t         start = SDL_GetTicksNS();
	vrx_execution_t *steps = __real_vrx_build_compact_schedule(logical);
	REQUIRE(!measuring->schedule);
	measuring->schedule = SDL_GetTicksNS() - start;
	return steps;
}

extern __typeof__(vrx_declare_render_dependencies) __real_vrx_declare_render_dependencies;
bool                                               __wrap_vrx_declare_render_dependencies(vrx_analysis_t *g, vrx_choices_t choices)
{
	uint64_t start = SDL_GetTicksNS();
	bool     ok    = __real_vrx_declare_render_dependencies(g, choices);
	if (measuring) {
		REQUIRE(!measuring->dependencies);
		measuring->dependencies = SDL_GetTicksNS() - start;
	}
	return ok;
}

extern __typeof__(vrx_resolve_storage_hazards) __real_vrx_resolve_storage_hazards;
bool                                           __wrap_vrx_resolve_storage_hazards(vrx_analysis_t *g, uint32_t count)
{
	uint64_t start = SDL_GetTicksNS();
	bool     ok    = __real_vrx_resolve_storage_hazards(g, count);
	if (measuring) {
		REQUIRE(!measuring->hazards);
		measuring->hazards = SDL_GetTicksNS() - start;
	}
	return ok;
}

extern __typeof__(vrx_instantiate) __real_vrx_instantiate;
bool                               __wrap_vrx_instantiate(const vrx_recording_t *r, const vrx_snapshot_t *snapshot)
{
	uint64_t start = SDL_GetTicksNS();
	bool     ok    = __real_vrx_instantiate(r, snapshot);
	REQUIRE(!measuring->instantiate);
	measuring->instantiate = SDL_GetTicksNS() - start;
	return ok;
}
