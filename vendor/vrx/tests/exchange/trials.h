/* Private native trial and execution paths. The view and right index
 * supplied to scan use phase coordinates, the search uses local indices. */
static inline work_score work_exchange_score(const work_exchange_input *view, size_t right, size_t *count)
{
	*count = scan(view, view->first + right, NULL);
	return *count ? WORK_SCORED : WORK_SCORE_ERROR;
}

static bool exchange_interval(const work_exchange_input *view, size_t n, vrx_entry_t *order)
{
	size_t      before = scan(view, 0, NULL);
	work_choice choice;
	if (!before || !work_choose_exchange(view, n, before, &choice))
		return false;
	if (choice.right) {
		vrx_entry_t *pair = order + choice.right - 1;
		vrx_entry_t  left = pair[0];
		pair[0]           = pair[1];
		pair[1]           = left;
	}
	return true;
}

#ifdef VRX_TEST_SELECT
#include "select.h"
#endif

static bool build(vrx_phase_plan_t *phase, const vrx_inputs_t *inputs)
{
	if (inputs->mode == VRX_COMPILE_OPTIMIZED && phase->order == VRX_PHASE_UNORDERED) {
		for (uint32_t first = 0; first < phase->count;) {
			work_exchange_input view = {phase->entries, inputs, first, phase->scratch[first].interval};
			size_t              n    = view.interval.end - first;
			if (n > 1) {
#ifdef VRX_TEST_SELECT
				if (!select_interval(&view, n, phase->entries + first))
#else
				if (!exchange_interval(&view, n, phase->entries + first))
#endif
					return false;
			}
			first = view.interval.end;
		}
	}
	phase->used = phase->generated = phase->combined = phase->tables = phase->table_bytes = 0;
	for (uint32_t first = 0; first < phase->count;) {
		work_exchange_input view = {phase->entries, inputs, first, phase->scratch[first].interval};
		if (!scan(&view, 0, phase))
			return false;
		first = view.interval.end;
	}
	return true;
}
