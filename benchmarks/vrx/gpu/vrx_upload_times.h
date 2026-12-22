#pragma once
#include <stdint.h>
#include <stdbool.h>

/* GNU linker probes in the offscreen experiment only. */
typedef struct {
	uint64_t wait, validate, replay, submit;
} upload_times_t;
extern upload_times_t upload_times;
