/* Compile the same plan checks with per-member storage permissions.
 * A separate translation unit keeps the ordinary planner byte-identical.
 * Dispatch once per plan, outside the group and draw loops. */
#include "lower.h"
#define VRX_RUN_PLAN
#define vrx_instantiate run_instantiate
#include "instantiate.c"
