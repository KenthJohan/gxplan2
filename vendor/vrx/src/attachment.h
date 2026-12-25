#pragma once
#include "vrx/vrx_pass.h"
#include <stdbool.h>

/* Shared by logical declaration validation and the independent T2 reader. */
static inline bool vrx_color_actions(vrx_color_attachment_t color, bool stored)
{
	return (color.load == VRX_CLEAR || color.load == VRX_LOAD_DISCARD || (color.load == VRX_LOAD && stored)) &&
	       (color.store == VRX_STORE || color.store == VRX_STORE_DISCARD);
}

static inline bool vrx_color_valid(vrx_color_attachment_t color, bool stored)
{
	return color.target == VRX_FRAME_COLOR && vrx_color_actions(color, stored);
}
