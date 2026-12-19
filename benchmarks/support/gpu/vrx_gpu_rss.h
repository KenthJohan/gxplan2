#pragma once
#include <stdlib.h>
#include <unistd.h>

static unsigned long resident_bytes(void)
{
	FILE         *statm = fopen("/proc/self/statm", "r");
	unsigned long pages;
	if (!statm || fscanf(statm, "%*u %lu", &pages) != 1)
		abort();
	fclose(statm);
	return pages * sysconf(_SC_PAGESIZE);
}
