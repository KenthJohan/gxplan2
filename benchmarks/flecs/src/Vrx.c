#include "Vrx.h"
#include "../../support/simulation/vrx_simulation.h"
#include <string.h>

static ECS_COMPONENT_DECLARE(Key);
static ECS_COMPONENT_DECLARE(Matrix);
static ECS_COMPONENT_DECLARE(Binding);
static ECS_COMPONENT_DECLARE(Position);
static ECS_COMPONENT_DECLARE(Velocity);
static ECS_COMPONENT_DECLARE(Transform);

struct SimulationState {
	Position  *position;
	Velocity  *velocity;
	Transform *transform;
	int        x[64], speed[64], published[64];
};

/* Fixed logical slots survive row moves. Mesh groups start contiguous,
 * then one percent of the asteroid bindings rotate every step. */
static Binding description(const World *w, unsigned id)
{
	unsigned mesh = 0, material = 0;
	switch (w->config.scene) {
	case ASTEROIDS:
		mesh     = (id / 50 + w->versions[id]) % MESHES;
		material = mesh % TEXTURES;
		break;
	case MIXED_WORLD:
		mesh     = id < 75000 ? 0 : (id / 4) % 16;
		material = id < 75000 ? (id / 4) % TEXTURES : 9 - id % TEXTURES;
		break;
	case UI:
		material = 9 - id % TEXTURES;
		break;
	case CHURN:
		material = w->versions[id] % TEXTURES;
		break;
	default:
		break;
	}
	return (Binding){mesh, material};
}

static void bind_object(World *w, unsigned id)
{
	Binding      b = description(w, id);
	ecs_entity_t e = w->entities[id];
	switch (w->config.layout) {
	case HANDLES:
		ecs_set_ptr(w->world, e, Binding, &b);
		break;
	case EXTERNAL:
		w->external[id] = b;
		break;
	case RELATIONS:
		ecs_add_pair(w->world, e, w->relation, w->templates[b.mesh]);
		break;
	case SHARED:
		ecs_add_pair(w->world, e, EcsIsA, w->templates[b.mesh]);
		break;
	case HYBRID:
		ecs_set(w->world, e, Binding, {b.mesh, 0});
		ecs_add_pair(w->world, e, w->relation, w->templates[b.material]);
		break;
	}
}

static void create(World *w, unsigned id)
{
	ecs_world_t *world = w->world;
	ecs_entity_t e = w->entities[id] = ecs_new(world);
	ecs_set(world, e, Key, {id});
	ecs_add(world, e, Matrix);
	bind_object(w, id);
	if (w->motion) {
		int v = id % 64;
		ecs_set(world, e, Position, {0});
		ecs_set(world, e, Velocity, {v, 2 * v, 3 * v});
		ecs_add(world, e, Transform);
	}
}

/* Retain a table snapshot only between structural barriers. Flatten its
 * row ranges for balanced jobs even for one large archetype. */
static void query(World *w)
{
	ecs_iter_t it    = ecs_query_iter(w->world, w->query);
	unsigned   total = 0;
	w->tables        = 0;
	while (ecs_query_next(&it)) {
		REQUIRE(w->tables < MESHES + 2 && it.count > 0);
		Span *span = &w->spans[w->tables++];
		*span      = (Span){.keys = ecs_field(&it, Key, 0), .matrices = ecs_field(&it, Matrix, 1), .first = total, .count = it.count};
		switch (w->config.layout) {
		case HANDLES:
			span->bindings = ecs_field(&it, Binding, 2);
			break;
		case SHARED:
			REQUIRE(!ecs_field_is_self(&it, 2));
			span->common = *ecs_field(&it, Binding, 2);
			break;
		case RELATIONS:
		case HYBRID: {
			unsigned     index  = w->config.layout == HYBRID ? 3 : 2;
			ecs_entity_t target = ecs_pair_second(w->world, ecs_field_id(&it, index));
			span->common        = *ecs_get(w->world, target, Binding);
			if (index == 3)
				span->bindings = ecs_field(&it, Binding, 2);
			break;
		}
		case EXTERNAL:
			break;
		}
		if (w->motion) {
			REQUIRE(it.count == (int)w->count);
			w->motion->position  = ecs_field(&it, Position, 3);
			w->motion->velocity  = ecs_field(&it, Velocity, 4);
			w->motion->transform = ecs_field(&it, Transform, 5);
		}
		total += it.count;
	}
	REQUIRE(total == w->count);
}

static bool simulate(void *arg, unsigned lane)
{
	World           *w     = arg;
	unsigned         n     = executor(w->simulation)->workers;
	unsigned         start = w->count * lane / n, end = w->count * (lane + 1) / n;
	SimulationState *m = w->motion;
	advance_orbit(m->position + start, m->velocity + start, m->transform + start, end - start);
	return true;
}

Batch *begin_tick(World *w, Sample *s)
{
	SimulationState *m = w->motion;
	memcpy(m->published, m->x, sizeof m->x);
	s->tick = SDL_GetTicksNS();
	return launch(w->simulation, executor(w->simulation)->workers, simulate, w);
}

void finish_tick(World *w, Sample *s, Batch *batch)
{
	s->tick_end        = join_batch(batch);
	s->tick            = s->tick_end - s->tick;
	SimulationState *m = w->motion;
	for (unsigned j = 0; j < 64; j++) {
		m->speed[j] += m->x[j] > 0 ? -1 : 1;
		m->x[j] += m->speed[j];
	}
}

/* World-space coordinates in grid cells. Each camera has an orthographic
 * transform. Keep the two city views in separate halves of the target. */
static Matrix model(const World *w, unsigned id, int motion)
{
	Scene    scene = w->config.scene;
	unsigned cell  = scene == UI ? id / 2 : scene == MIXED_WORLD && id >= 75000 ? id & ~3u :
	                                                                              id;
	float    x = cell / w->rows + .5f, y = cell % w->rows + .5f;
	if (scene == CROWD || scene == PARTICLES)
		y += motion / 4096.f;
	if (scene == CHURN)
		y += .125f * (w->versions[id] % 4);
	return (Matrix){{[0] = 1, [5] = 1, [10] = 1, [12] = x, [13] = y, [15] = 1}};
}

static bool propagate(void *arg, unsigned lane)
{
	World   *w     = arg;
	unsigned first = w->count * lane / w->config.workers, end = w->count * (lane + 1) / w->config.workers;
	for (unsigned t = 0; t < w->tables; t++) {
		Span    *span = &w->spans[t];
		unsigned a = SDL_max(first, span->first), b = SDL_min(end, span->first + span->count);
		for (unsigned i = a; i < b; i++) {
			unsigned row = i - span->first, id = span->keys[row].slot;
			int      delta      = w->motion ? (int)w->motion->transform[row].m[12] : (int)((w->step + id) % 1024);
			span->matrices[row] = model(w, id, delta);
		}
	}
	return true;
}

static void parallel(World *w, vrx_compile_job_t job)
{
	const vrx_executor_t *e = executor(w->pool);
	REQUIRE(e->dispatch(e->user, e->workers, job, w));
}

void world_init(World *w, Config config)
{
	*w = (World){.config = config, .world = ecs_init(), .views = config.scene == CITY ? 2 : 1, .columns = 400, .rows = 250};
	if (config.scene == UI) {
		w->columns = 100;
		w->rows    = 100;
	}
	if (config.scene == PARTICLES) {
		w->columns = 1000;
		w->rows    = 1000;
	}
	if (config.scene == ASTEROIDS)
		w->columns = 200;
	unsigned n = w->count = w->columns * w->rows;
	w->pool               = pool_create(config.workers);
	w->simulation         = config.simulation == SPLIT ? pool_create(LANES - config.workers) : w->pool;
	w->entities           = calloc(n, sizeof *w->entities);
	w->versions           = calloc(n, sizeof *w->versions);
	w->spans              = calloc(MESHES + 2, sizeof *w->spans);
	w->dirty              = calloc(n, sizeof *w->dirty);
	w->cache              = calloc(n, sizeof *w->cache);
	w->order              = calloc(n, sizeof *w->order);
	REQUIRE(w->entities && w->versions && w->spans && w->dirty && w->cache && w->order);
	ecs_world_t *world = w->world;
	ECS_COMPONENT_DEFINE(world, Key);
	ECS_COMPONENT_DEFINE(world, Matrix);
	ECS_COMPONENT_DEFINE(world, Binding);
	w->moved    = ecs_new(world);
	w->relation = ecs_new(world);
	ecs_add_id(world, w->relation, EcsExclusive);
	ecs_query_desc_t desc = {.cache_kind = EcsQueryCacheAll, .terms = {{.id = ecs_id(Key), .inout = EcsIn}, {.id = ecs_id(Matrix)}}};
	if (config.layout == SHARED)
		ecs_add_pair(world, ecs_id(Binding), EcsOnInstantiate, EcsInherit);
	if (config.layout == EXTERNAL) {
		w->external = calloc(n, sizeof *w->external);
		REQUIRE(w->external);
	} else if (config.layout != RELATIONS)
		desc.terms[2].id = ecs_id(Binding);
	if (config.layout == RELATIONS || config.layout == HYBRID)
		desc.terms[config.layout == HYBRID ? 3 : 2].id = ecs_pair(w->relation, EcsWildcard);
	if (config.layout == RELATIONS || config.layout == SHARED || config.layout == HYBRID) {
		unsigned count = config.layout == HYBRID ? TEXTURES : MESHES;
		for (unsigned j = 0; j < count; j++) {
			w->templates[j] = ecs_new(world);
			ecs_set(world, w->templates[j], Binding, {j, j % TEXTURES});
		}
	}
	if (config.simulation != IDLE) {
		ECS_COMPONENT_DEFINE(world, Position);
		ECS_COMPONENT_DEFINE(world, Velocity);
		ECS_COMPONENT_DEFINE(world, Transform);
		desc.terms[3].id = ecs_id(Position);
		desc.terms[4].id = ecs_id(Velocity);
		desc.terms[5].id = ecs_id(Transform);
		w->motion        = calloc(1, sizeof *w->motion);
		REQUIRE(w->motion);
		for (int j = 0; j < 64; j++)
			w->motion->speed[j] = j;
	}
	for (unsigned id = 0; id < n; id++)
		create(w, id);
	w->query = ecs_query_init(world, &desc);
	REQUIRE(w->query);
	query(w);
	if (w->motion) {
		for (int j = 0; j < 100; j++) {
			Sample s = {0};
			finish_tick(w, &s, begin_tick(w, &s));
		}
	}
	parallel(w, propagate);
	extract(w, &(Sample){0});
}

void world_fini(World *w)
{
	if (w->simulation != w->pool)
		pool_destroy(w->simulation);
	pool_destroy(w->pool);
	ecs_query_fini(w->query);
	REQUIRE(!ecs_fini(w->world));
	free(w->motion);
	free(w->entities);
	free(w->external);
	free(w->versions);
	free(w->spans);
	free(w->order);
	free(w->dirty);
	free(w->cache);
}

/* Both strategies receive the same sorted change stream. A coprime
 * permutation scatters exactly the requested number of updates. */
static void churn(World *w, Sample *s)
{
	uint64_t start = SDL_GetTicksNS();
	unsigned count = w->count * w->config.rate / 100;
	for (unsigned id = 0; id < w->count; id++) {
		unsigned rank = (id * (w->config.scattered ? 7919u : 1u) + w->step * 137u) % w->count;
		if (rank >= count)
			continue;
		if (!s->ranges || w->dirty[s->ranges - 1].first + w->dirty[s->ranges - 1].count != id)
			w->dirty[s->ranges++] = (Range){id, 0};
		unsigned length = ++w->dirty[s->ranges - 1].count;
		if (length > s->longest)
			s->longest = length;
	}
	s->tracking = SDL_GetTicksNS() - start;
	for (unsigned j = 0; j < s->ranges; ++j) {
		Range r = w->dirty[j];
		for (unsigned id = r.first; id < r.first + r.count; ++id) {
			w->versions[id]++;
			ecs_entity_t e = w->entities[id];
			if (s->changed % 100 == 0) {
				ecs_delete(w->world, e);
				create(w, id);
				REQUIRE(w->entities[id] != e);
				s->replacements++;
			} else {
				if (s->changed % 100 == 1) {
					if (ecs_has_id(w->world, e, w->moved))
						ecs_remove_id(w->world, e, w->moved);
					else
						ecs_add_id(w->world, e, w->moved);
					s->migrations++;
				}
				bind_object(w, id);
			}
			s->changed++;
		}
	}
	REQUIRE(s->changed == count);
}

void update(World *w, Sample *s)
{
	w->step++;
	uint64_t start = SDL_GetTicksNS();
	Scene    scene = w->config.scene;
	if (scene == CHURN)
		churn(w, s);
	if (scene == ASTEROIDS) {
		for (unsigned id = w->step % 100; id < w->count; id += 100) {
			ecs_entity_t e   = w->entities[id];
			unsigned     old = description(w, id).mesh;
			if (w->config.layout == SHARED)
				ecs_remove_pair(w->world, e, EcsIsA, w->templates[old]);
			w->versions[id]++;
			bind_object(w, id);
			if (w->config.layout == RELATIONS || w->config.layout == SHARED || w->config.layout == HYBRID)
				s->migrations++;
			s->changed++;
		}
	}
	if (scene == MIXED_WORLD || scene == UI) {
		for (unsigned id = w->step % 100; id < w->count; id += 100) {
			ecs_entity_t e = w->entities[id];
			if (ecs_has_id(w->world, e, w->moved))
				ecs_remove_id(w->world, e, w->moved);
			else
				ecs_add_id(w->world, e, w->moved);
			s->migrations++;
		}
	}
	uint64_t changed = SDL_GetTicksNS();
	query(w);
	uint64_t queried = SDL_GetTicksNS();
	if (scene == CROWD || scene == PARTICLES) {
		parallel(w, propagate);
		s->changed = w->count;
	} else if (scene == CHURN) {
		for (unsigned i = 0; i < s->ranges; i++) {
			Range r = w->dirty[i];
			for (unsigned j = r.first; j < r.first + r.count; j++)
				*ecs_get_mut(w->world, w->entities[j], Matrix) = model(w, j, 0);
		}
	}
	s->maintenance = changed - start;
	s->query       = queried - changed;
	s->propagation = SDL_GetTicksNS() - queried;
	s->tables      = w->tables;
}

static bool gather(void *arg, unsigned lane)
{
	World   *w     = arg;
	unsigned first = w->count * lane / w->config.workers, end = w->count * (lane + 1) / w->config.workers;
	for (unsigned t = 0; t < w->tables; t++) {
		Span    *span = w->spans + t;
		unsigned a = SDL_max(first, span->first), b = SDL_min(end, span->first + span->count);
		for (unsigned i = a; i < b; i++) {
			unsigned row = i - span->first, id = span->keys[row].slot;
			Binding  b = span->common;
			switch (w->config.layout) {
			case HANDLES:
				b = span->bindings[row];
				break;
			case EXTERNAL:
				b = w->external[id];
				break;
			case HYBRID:
				b.mesh = span->bindings[row].mesh;
				break;
			case SHARED:
			case RELATIONS:
				break;
			}
			w->cache[id] = (Record){span->matrices[row], b};
			if (w->config.scene == ASTEROIDS)
				w->order[i] = id;
		}
	}
	return true;
}

void extract_range(World *w, Range r)
{
	for (unsigned j = r.first; j < r.first + r.count; j++) {
		ecs_entity_t e = w->entities[j];
		w->cache[j]    = (Record){*ecs_get(w->world, e, Matrix), *ecs_get(w->world, e, Binding)};
	}
}

void extract(World *w, Sample *s)
{
	uint64_t start = SDL_GetTicksNS();
	if (w->config.incremental && w->step) {
		for (unsigned i = 0; i < s->ranges; i++)
			extract_range(w, w->dirty[i]);
	} else
		parallel(w, gather);
	s->extraction += SDL_GetTicksNS() - start;
}

void check_world(const World *w)
{
	const SimulationState *m = w->motion;
	for (unsigned i = 0; i < w->count; i++) {
		int    delta    = m ? m->published[i % 64] : (int)((w->step + i) % 1024);
		Record expected = {model(w, i, delta), description(w, i)};
		REQUIRE(!memcmp(w->cache + i, &expected, sizeof expected));
		if (m) {
			int       x = m->x[i % 64], v = m->speed[i % 64];
			Transform t = {{[0] = 1, [5] = 1, [10] = 1, [12] = x, [13] = 2 * x, [14] = 3 * x, [15] = 1}};
			REQUIRE(m->position[i].x == x && m->position[i].y == 2 * x && m->position[i].z == 3 * x);
			REQUIRE(m->velocity[i].x == v && m->velocity[i].y == 2 * v && m->velocity[i].z == 3 * v);
			REQUIRE(!memcmp(&t, m->transform + i, sizeof t));
		}
	}
}

bool in_camera(const World *w, unsigned id, unsigned view)
{
	/* Independent integer oracle for the two 240-column frusta. */
	if (w->config.scene != CITY)
		return true;
	unsigned column = id / w->rows;
	return view ? column >= 160 : column < 240;
}

static Instance project_record(const World *w, Record r, unsigned id, unsigned view)
{
	Scene    scene = w->config.scene;
	unsigned phase = 0, depth = 0;
	Matrix   m     = r.world;
	float    width = w->columns, height = w->rows, x = 0, y = 0;
	if (scene == CITY) {
		phase = view;
		width = 240;
		x     = view ? 160 : 0;
		height *= 2;
		y = view ? w->rows : 0;
	}
	if (scene == MIXED_WORLD) {
		phase = id / 25000;
		if (phase == 3)
			depth = (id / 2) % 8;
	}
	m.m[0] /= width;
	m.m[5] /= height;
	m.m[12] = (m.m[12] - x) * 2 / width - 1;
	m.m[13] = 1 - (m.m[13] + y) * 2 / height;
	return (Instance){.slot = id, .binding = r.binding, .phase = phase, .depth = depth, .model = m};
}

Instance expected_instance(const World *w, unsigned id, unsigned view)
{
	int delta = w->motion ? w->motion->published[id % 64] : (int)((w->step + id) % 1024);
	return project_record(w, (Record){model(w, id, delta), description(w, id)}, id, view);
}

/* Each lane owns its own compact output, including both views. The
 * enclosing column bound includes the half-width of every triangle. */
static bool project_job(void *arg, unsigned lane)
{
	Frame    *f     = arg;
	World    *w     = f->world;
	unsigned  first = w->count * lane / w->config.workers, end = w->count * (lane + 1) / w->config.workers;
	Instance *out  = f->instances + first * w->views;
	unsigned  view = f->view;
	float     left = view ? 160 : 0, right = left + 240;
	unsigned  table = 0;
	/* Publish a lane count once. Touching a shared cache line for every
	 * object can dominate the cost of the visibility test itself. */
	unsigned count = f->totals[lane];
	for (unsigned i = first; i < end;) {
		unsigned stop    = i + 1;
		bool     visible = true;
		if (w->config.scene == CITY && (f->reference || w->config.visibility != ALL)) {
			if (f->reference)
				visible = in_camera(w, i, view);
			else {
				if (w->config.visibility == GROUPS)
					stop = SDL_min(end, (i / w->rows + 1) * w->rows);
				float x = w->cache[i].world.m[12];
				visible = x + .5f > left && x - .5f < right;
			}
		}
		if (visible) {
			for (unsigned j = i; j < stop; j++) {
				unsigned id = j;
				if (!f->reference && w->config.scene == ASTEROIDS) {
					id = w->order[j];
					while (j >= w->spans[table].first + w->spans[table].count)
						table++;
				}
				Instance inst = f->reference ? expected_instance(w, id, view) : project_record(w, w->cache[id], id, view);
				inst.table    = table;
				out[count++]  = inst;
			}
		}
		i = stop;
	}
	f->totals[lane] = count;
	return true;
}

void project(Frame *f, Sample *s)
{
	World *w = f->world;
	memset(f->totals, 0, sizeof f->totals);
	f->count = 0;
	for (f->view = 0; f->view < w->views; f->view++) {
		if (!f->reference && (!f->view || !w->config.reuse))
			extract(w, s);
		uint64_t              start = SDL_GetTicksNS();
		const vrx_executor_t *e     = executor(w->pool);
		REQUIRE(e->dispatch(e->user, e->workers, project_job, f));
		s->visibility += SDL_GetTicksNS() - start;
	}
	for (unsigned lane = 0; lane < w->config.workers; lane++) {
		f->count += f->totals[lane];
		s->visible += f->totals[lane];
	}
	/* The unculled control never tests individual objects. The two
	 * cameras each cover 240 of the 400 columns. */
	if (w->config.scene == CITY && w->config.visibility == ALL && !f->reference)
		s->visible = w->views * 240 * w->rows;
}
