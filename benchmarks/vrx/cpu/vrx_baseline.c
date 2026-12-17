#include "replay.h"

enum { SAMPLES = 5,
	EXTENDED   = 101 };

#ifdef VRX_BENCH_NO_COMPILER_TIMERS
static const bool timers = false;
#else
static const bool timers = true;
#endif

typedef struct {
	uint64_t            cpu_ns, record, sync, serial;
	size_t              t2_bytes;
	int                 trial;
	vrx_compile_stats_t stats;
} sample_t;

static uint64_t stage_time(const vrx_compile_stats_t *t)
{
	return t->gather_ns + t->partition_ns + t->sort_ns + t->batch_ns + t->resolve_ns + t->validate_ns + t->instance_ns + t->allocate_ns + t->copy_ns + t->emit_ns;
}

static int by_cpu_time(const void *a, const void *b)
{
	uint64_t x = ((const sample_t *)a)->cpu_ns, y = ((const sample_t *)b)->cpu_ns;
	return (x > y) - (x < y);
}

static void print_duration(uint64_t ns)
{
	if (timers)
		printf("%" PRIu64 ",", ns);
	else
		printf("NA,");
}

typedef enum { STANDARD,
	EXTENDED_RUN,
	CONTROL } series_t;

static bool parallel;

static void run(const scene_t *s, vrx_compile_mode_t mode, series_t series)
{
	replay_t ctx = {0};
	replay_init(&ctx, s);
	sample_t samples[EXTENDED];
	pool_t   pool       = {0};
	bool     persistent = series != STANDARD;
	if (persistent)
		pool_init(&pool.pool, s->workers);
	int  count     = (persistent || s->n == 2) ? EXTENDED : SAMPLES;
	bool reference = mode == VRX_COMPILE_REFERENCE;
	for (int trial = -1; trial < count; ++trial) {
		uint64_t start = SDL_GetTicksNS();
		assert(vrx_t2_sdlgpu_begin(&ctx.backend));
		assert(vrx_frame_begin(&ctx.frame, ctx.backend.resources, &ctx.backend.transforms, &ctx.desc));
		targets_t targets = produce(s, &ctx.frame, &ctx.backend.transforms, ctx.buffers, &pool, persistent);
		uint64_t  serial  = SDL_GetTicksNS();
		if (parallel)
			assert(vrx_frame_compile_parallel(&ctx.frame, &ctx.list, mode, &pool.pool.executor));
		else
			assert(vrx_frame_compile(&ctx.frame, &ctx.list, mode));
		uint64_t end = SDL_GetTicksNS();
		assert(stage_time(&ctx.list.stats) <= ctx.list.stats.compile_ns && ctx.list.stats.compile_ns <= end - serial);
		assert(timers || !ctx.list.stats.compile_ns);
		assert(pool.record + pool.sync <= serial - start);
		verify(s, &ctx.list, ctx.order, ctx.expected, ctx.storage, reference, ctx.buffers, targets);
		assert(vrx_t2_sdlgpu_cancel(&ctx.backend));
		if (trial >= 0)
			samples[trial] = (sample_t){end - start, pool.record, pool.sync, end - serial, ctx.list.head, trial, ctx.list.stats};
	}
	if (persistent)
		pool_fini(&pool.pool);
	else
		qsort(samples, count, sizeof(*samples), by_cpu_time);
	for (int i = persistent ? 0 : count / 2; i < (persistent ? count : count / 2 + 1); i++) {
		const sample_t            *sample = &samples[i];
		const vrx_compile_stats_t *t      = &sample->stats;
		if (series == CONTROL)
			printf("%s,", timers ? "on" : "off");
		printf("%s,%u,%s,ok,%u,%u,%u,%" PRIu64 ",%u,%u,%" PRIu64 ",%u,%u,%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%zu,",
		s->name, s->workers, reference ? "reference" : "optimized", t->input_draws, t->emitted_draws, t->batches, t->instances,
		t->pipeline_changes, t->material_changes, t->buffer_changes, t->requested_copies, t->emitted_copies,
		t->useful_bytes, t->transferred_bytes, t->peak_bytes, sample->t2_bytes);
		print_duration(t->sort_ns);
		print_duration(t->batch_ns);
		print_duration(t->compile_ns);
		printf("%" PRIu64 ",NA,%d,%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",", sample->cpu_ns, sample->trial, pool.pool.startup, sample->record, sample->sync);
		print_duration(t->gather_ns);
		print_duration(t->partition_ns);
		printf("%" PRIu64 ",%" PRIu64 ",", sample->serial, t->t1_bytes);
		print_duration(t->resolve_ns);
		print_duration(t->validate_ns);
		print_duration(t->instance_ns);
		print_duration(t->allocate_ns);
		print_duration(t->copy_ns);
		print_duration(t->emit_ns);
		print_duration(sample->serial - stage_time(t));
		if (s->n)
			printf("%.6f,%.6f,%.6f,%.6f,", (double)t->t1_bytes / s->n, (double)sample->t2_bytes / s->n, (double)t->t1_bytes / t->emitted_draws, (double)sample->t2_bytes / t->emitted_draws);
		else
			printf("NA,NA,NA,NA,");
		if (t->batches)
			printf("%.6f,%.6f\n", (double)t->t1_bytes / t->batches, (double)sample->t2_bytes / t->batches);
		else
			puts("NA,NA");
	}
	replay_fini(&ctx);
}

int main(int argc, char **argv)
{
	parallel      = argc == 2 && !strcmp(argv[1], "--parallel-controls");
	bool unique   = argc == 2 && !strcmp(argv[1], "--unique-control");
	bool controls = unique || parallel || (argc == 2 && !strcmp(argv[1], "--controls"));
	if (controls)
		printf("timers,");
	puts("scene,workers,mode,result,input,draws,batches,instances,pipelines,materials,buffers,requests,copies,useful_B,transfer_B,peak_B,t2_B,sort_ns,batch_ns,compile_ns,cpu_ns,gpu_ns,sample,startup_ns,record_ns,sync_ns,gather_ns,partition_ns,serial_ns,t1_B,resolve_ns,validate_ns,instance_ns,allocate_ns,copy_ns,emit_ns,other_ns,t1_B_per_draw,t2_B_per_input,t1_B_per_emitted,t2_B_per_emitted,t1_B_per_batch,t2_B_per_batch");
	if (unique) {
		run(&(scene_t){"unique", UNIQUE, LARGE, 1}, VRX_COMPILE_OPTIMIZED, CONTROL);
		return 0;
	}
	if (controls || (argc == 2 && !strcmp(argv[1], "--extended"))) {
		series_t series = controls ? CONTROL : EXTENDED_RUN;
		for (unsigned n = 1; n <= MAX_WORKERS; n *= 2) {
			run(&(scene_t){"identical", IDENTICAL, LARGE, n}, VRX_COMPILE_OPTIMIZED, series);
			run(&(scene_t){"phases", PHASES, LARGE, n}, VRX_COMPILE_OPTIMIZED, series);
			if (controls) {
				run(&(scene_t){"unique", UNIQUE, LARGE, n}, VRX_COMPILE_OPTIMIZED, series);
				run(&(scene_t){"materials", RANDOM, LARGE, n}, VRX_COMPILE_OPTIMIZED, series);
			}
		}
		if (controls) {
			run(&(scene_t){"sorted", SORTED, LARGE, 1}, VRX_COMPILE_OPTIMIZED, series);
			run(&(scene_t){"empty", EMPTY, 0, 1}, VRX_COMPILE_OPTIMIZED, series);
			run(&(scene_t){"tiny", TINY, 1, 1}, VRX_COMPILE_OPTIMIZED, series);
		}
		return 0;
	}
	assert(argc == 1);
	for (size_t i = 0; i < sizeof(scenes) / sizeof(*scenes); ++i) {
		run(&scenes[i], VRX_COMPILE_REFERENCE, STANDARD);
		run(&scenes[i], VRX_COMPILE_OPTIMIZED, STANDARD);
	}
	return 0;
}
