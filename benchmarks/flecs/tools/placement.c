#define _GNU_SOURCE
#include <pthread.h>
#include <assert.h>
#include <stdlib.h>

/* The unique control has one persistent producer. Leave the caller pinned
 * to its original CPU while varying the producer's CPU independently. */
extern __typeof__(pthread_create) __real_pthread_create;
int                               __wrap_pthread_create(pthread_t *thread, const pthread_attr_t *attrs, void *(*fn)(void *), void *arg)
{
	assert(!attrs && getenv("LANE_CPU"));
	pthread_attr_t options;
	cpu_set_t      cpus;
	CPU_ZERO(&cpus);
	CPU_SET(atoi(getenv("LANE_CPU")), &cpus);
	assert(!pthread_attr_init(&options));
	assert(!pthread_attr_setaffinity_np(&options, sizeof(cpus), &cpus));
	int result = __real_pthread_create(thread, &options, fn, arg);
	assert(!pthread_attr_destroy(&options));
	return result;
}
