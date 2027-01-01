/* One plan, one view and a fresh slot per frame. Use the same producer,
 * shader and transfer path as the external material controls. */
#include "draws.h"
#include "../../vendor/vrx/src/rendering/vrx_t2.h"
#include <inttypes.h>
#include <time.h>

#ifdef VRX_BIND_DIAGNOSTIC
#include <assert.h>
#include "../vrx/gpu/graph/space.h"
#include "../../vendor/vrx/src/rendering/compiler/execution.h"
extern __typeof__(vrx_plan_compile) __real_vrx_plan_compile;
vrx_execution_plan_t               *__wrap_vrx_plan_compile(const vrx_graph_definition_t *d)
{
	tracing                 = true;
	vrx_execution_plan_t *p = __real_vrx_plan_compile(d);
	tracing                 = false;
	space_report(true);
	return p;
}
extern __typeof__(vrx_instantiate) __real_vrx_instantiate;
bool                               __wrap_vrx_instantiate(const vrx_recording_t *r, const vrx_snapshot_t *s)
{
	tracing = true;
	bool ok = __real_vrx_instantiate(r, s);
	tracing = false;
	REQUIRE(!used);
	return ok;
}
#endif

static uint64_t cpu_time(void)
{
	struct timespec t;
	REQUIRE(!clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t));
	return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

/* Independently reconstruct the material-major logical IDs, then follow
 * actual T2 bases and byte addresses through the single storage upload.
 * The external shader uses default records: the ID is the selected matrix. */
unsigned element_audit(const SceneInput *s, const vrx_t2cmd_list_t *list)
{
	uint32_t  n = s->count, counts[MATERIALS] = {0}, cursor[MATERIALS] = {0};
	unsigned *ids = malloc(n * sizeof(*ids));
	REQUIRE(ids);
	for (unsigned j = 0; j < n; j++)
		counts[s->items[j].binding.material]++;
	for (unsigned j = 1; j < MATERIALS; j++)
		cursor[j] = cursor[j - 1] + counts[j - 1];
	for (unsigned j = 0; j < n; j++)
		ids[cursor[s->items[j].binding.material]++] = j;
	const uint8_t *upload = NULL;
	unsigned       first = 0, base = 0, seen = 0, material = UINT32_MAX, sampler = UINT32_MAX;
	for (size_t pos = 0; pos < list->head;) {
		const uint8_t *p = list->buffer + pos;
		uint32_t       op;
		memcpy(&op, p, sizeof(op));
		size_t width = vrx_t2_op_size(op);
		REQUIRE(width && width <= list->head - pos);
		pos += width;
		switch (op) {
		case VRX_T2OP_UPLOAD_BUFFER: {
			vrx_t2cmd_upload_buffer_t u;
			memcpy(&u, p, sizeof(u));
			REQUIRE(!upload && u.destination.byte_size == 80 * n && u.source_offset + 80 * n <= list->staging_size);
			upload = list->ring->mapped_base + u.source_offset;
			first  = u.destination.byte_offset;
			break;
		}
		case VRX_T2OP_BIND_MATERIAL: {
			vrx_t2cmd_bind_handle_t h;
			memcpy(&h, p, sizeof(h));
			material = h.handle;
			break;
		}
		case VRX_T2OP_BIND_SAMPLERS: {
			vrx_t2cmd_samplers_t h;
			memcpy(&h, p, sizeof(h));
			sampler = h.material;
			break;
		}
		case VRX_T2OP_PUSH_INSTANCE_INDEX_OFFSET: {
			vrx_t2cmd_instance_index_offset_t b;
			memcpy(&b, p, sizeof(b));
			base = b.index;
			break;
		}
		case VRX_T2OP_DRAW_INDEXED: {
			vrx_t2cmd_draw_t draw;
			memcpy(&draw, p, sizeof(draw));
			REQUIRE(upload && draw.count == 3 && base == first / 16 + 4 * n + seen && draw.instance_count <= n - seen);
			for (unsigned k = 0; k < draw.instance_count; k++, seen++) {
				vrx_instance_record_t rec;
				memcpy(&rec, upload + 64 * n + 16 * seen, sizeof(rec));
				unsigned id = ids[seen], offset = 64 * (s->binned ? seen : id);
				REQUIRE(rec.byte_offset == first + offset && !rec.sequence && !rec.local_id && !rec.reserved);
				REQUIRE(material == s->items[id].binding.material && sampler == material);
				REQUIRE(!memcmp(upload + offset, &s->items[id].model, 64));
			}
			break;
		}
		}
	}
	REQUIRE(seen == n);
	unsigned crc = SDL_crc32(0, ids, n * sizeof(*ids));
	free(ids);
	return crc;
}

typedef struct {
	vrx_element_table_t  *table;
	vrx_element_handle_t *handles;
	ecs_entity_t         *occupants;
} Descriptions;

typedef struct {
	Sample      ecs;
	Observation renderer;
	uint64_t    extraction, publication, project, total;
	unsigned    fetched, runs, records, image;
} Result;

static vrx_element_desc_t describe(Binding b)
{
	return (vrx_element_desc_t){b.mesh + 1, b.material + 1, 1, {1, 64, 64}};
}

static Binding material(unsigned i)
{
	return (Binding){0, (i * 2654435761u) >> 24};
}

static void initialize(Descriptions *d, unsigned n, const World *w)
{
	d->handles = malloc(n * sizeof(*d->handles));
	d->table   = vrx_elements_create(n);
	REQUIRE(d->table && d->handles);
	if (w) {
		d->occupants = malloc(n * sizeof(*d->occupants));
		REQUIRE(d->occupants);
		memcpy(d->occupants, w->entities, n * sizeof(*d->occupants));
	}
	for (unsigned i = 0; i < n; i++) {
		d->handles[i] = vrx_element_insert(d->table, i, describe(w ? w->cache[i].binding : material(i)));
		REQUIRE(d->handles[i].generation);
	}
	REQUIRE(vrx_elements_publish(d->table));
}

/* Dirty extraction gathers complete records. Round the same requested
 * runs to touched pages once, including a partial final page. */
static void refresh(World *w, Descriptions *d, unsigned page, Result *r)
{
	Sample *s = &r->ecs;
	update(w, s);
	uint64_t start = SDL_GetTicksNS();
	if (!page) {
		extract(w, s);
		r->fetched    = w->count;
		r->extraction = SDL_GetTicksNS() - start;
		return;
	}
	unsigned end = 0;
	for (unsigned j = 0; j < s->ranges; j++) {
		Range    a     = w->dirty[j];
		unsigned first = SDL_max(end, a.first / page * page);
		end            = SDL_min(w->count, (a.first + a.count + page - 1) / page * page);
		if (first < end) {
			extract_range(w, (Range){first, end - first});
			r->fetched += end - first;
		}
	}
	r->extraction             = SDL_GetTicksNS() - start;
	start                     = SDL_GetTicksNS();
	vrx_element_table_t *next = vrx_elements_edit(d->table);
	REQUIRE(next);
	unsigned replacements = 0;
	for (unsigned j = 0; j < s->ranges; j++) {
		Range a = w->dirty[j];
		for (unsigned i = a.first; i < a.first + a.count; i++) {
			vrx_element_desc_t desc = describe(w->cache[i].binding);
			if (d->occupants[i] != w->entities[i]) {
				vrx_element_handle_t old = d->handles[i];
				REQUIRE(vrx_element_remove(next, old));
				d->handles[i] = vrx_element_insert(next, i, desc);
				REQUIRE(d->handles[i].generation && d->handles[i].generation != old.generation);
				d->occupants[i] = w->entities[i];
				replacements++;
			} else
				REQUIRE(vrx_element_update(next, d->handles[i], desc));
		}
	}
	REQUIRE(replacements == s->replacements && vrx_elements_publish(next));
	vrx_elements_release(d->table);
	d->table = next;
	for (unsigned i = 0; i < w->count;) {
		vrx_elements_t a = vrx_elements_changed(next, i);
		if (!a.count)
			break;
		REQUIRE(r->runs < s->ranges && w->dirty[r->runs].first == a.first && w->dirty[r->runs].count == a.count);
		r->runs++;
		r->records += a.count;
		i = a.first + a.count;
	}
	REQUIRE(r->runs == s->ranges && r->records == s->changed);
	r->publication = SDL_GetTicksNS() - start;
}

static void prepare_view(SceneInput *s, World *w, const Descriptions *d)
{
	if (d->table)
		REQUIRE(vrx_elements_retain(d->table));
	for (unsigned i = 0; i < s->count; i++) {
		Instance *item = s->items + i;
		if (d->table) {
			const vrx_element_desc_t *desc = vrx_element_get(d->table, d->handles[i]);
			REQUIRE(desc && desc->pipeline == 1 && desc->layout.id == 1 && desc->layout.stride == 64 && desc->layout.alignment == 64);
			item->binding = (Binding){desc->geometry - 1, desc->material - 1};
		} else
			item->binding = w ? w->cache[i].binding : s->batch ? material(i) :
			                                                     (Binding){0};
		item->slot = i;
		if (w) {
			/* The 6H camera projects world coordinates into the frame. */
			item->model = w->cache[i].world;
			float *m    = item->model.m;
			m[0] /= w->columns;
			m[5] /= w->rows;
			m[12] = m[12] * 2 / w->columns - 1;
			m[13] = 1 - m[13] * 2 / w->rows;
			if (s->controls.audit) {
				Instance expected = expected_instance(w, i, 0);
				REQUIRE(!memcmp(&expected.model, &item->model, sizeof(Matrix)));
				REQUIRE(item->binding.mesh == expected.binding.mesh && item->binding.material == expected.binding.material);
			}
		} else {
			grid_matrix(item->model.m, (grid_t){125, 80}, i, 0);
			if (s->batch && s->controls.audit)
				REQUIRE(item->binding.material == material(i).material && !item->binding.mesh);
		}
	}
	if (d->table)
		vrx_elements_release(d->table);
}

int main(int argc, char **argv)
{
	REQUIRE(argc == 9);
	const Renderer *api   = !strcmp(argv[1], "sdl") ? &vrx_renderer : &native_renderer;
	bool            churn = !strcmp(argv[2], "churn"), single = !strcmp(argv[2], "single"), audit = atoi(argv[8]);
	unsigned        page = atoi(argv[3]), imports = atoi(argv[4]), rate = atoi(argv[5]), frames = atoi(argv[7]), warm = audit ? 0 : churn ? 4 :
	                                                                                                                                        5;
	World           world, *w = churn ? &world : NULL;
	if (w)
		world_init(w, (Config){.scene = CHURN, .workers = 1, .rate = rate, .scattered = atoi(argv[6])});
	unsigned   n = w ? w->count : single ? 256 :
	                                       10000;
	SceneInput s = {.controls = {.recording = REUSED_PLAN, .audit = audit}, .kind = VARIED, .resident = true, .batch = !single, .binned = churn || !strcmp(argv[2], "bins"), .count = n, .meshes = n, .vertices_B = n * 60, .indices_B = (n * 6 + 3) & ~3u, .imports = imports};
	s.items      = calloc(n, sizeof(Instance));
	s.vertices   = malloc(s.vertices_B);
	s.indices    = calloc(1, s.indices_B);
	REQUIRE(s.items && s.vertices && s.indices);
	for (unsigned j = 0; j < n; j++) {
		float c = shade(j) / 255.f;
		memcpy(s.vertices + 3 * j, (vertex_t[]){{{0, -.8f}, {c, 0, c}}, {{.8f, .8f}, {c, 0, c}}, {{-.8f, .8f}, {c, 0, c}}}, 60);
		memcpy(s.indices + 3 * j, (uint16_t[]){0, 1, 2}, 6);
	}
	for (unsigned i = 0; i < MATERIALS; i++)
		s.samples[i] = (vrx_texture_view_t){vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	api->init(&s);
	wait_device();
	uint64_t     start = SDL_GetTicksNS();
	Descriptions d     = {0};
	if (page)
		initialize(&d, n, w);
	uint64_t setup   = SDL_GetTicksNS() - start;
	Result  *samples = calloc(warm + frames, sizeof(*samples));
	REQUIRE(samples);
	uint64_t cpu = 0, wall = 0;
	for (unsigned k = 0; k < warm + frames; k++) {
		if (k == warm) {
			wait_device();
			cpu  = cpu_time();
			wall = SDL_GetTicksNS();
		}
		Result *r = samples + k;
		start     = SDL_GetTicksNS();
		if (w)
			refresh(w, &d, page, r);
		uint64_t project_start = SDL_GetTicksNS();
		prepare_view(&s, w, &d);
		r->project = SDL_GetTicksNS() - project_start;
		measuring  = &r->renderer;
		api->render(&s, measuring);
		measuring = NULL;
		r->total  = SDL_GetTicksNS() - start;
		if (audit) {
			if (w)
				check_world(w);
			static uint32_t pixels[PIXELS];
			api->read(pixels);
			r->image  = SDL_crc32(0, pixels, sizeof(pixels));
			FILE *out = fopen("image.bgra", "ab");
			REQUIRE(out && fwrite(pixels, sizeof(pixels), 1, out) == 1 && !fclose(out));
		}
	}
	wait_device();
	wall            = SDL_GetTicksNS() - wall;
	cpu             = cpu_time() - cpu;
	size_t retained = page ? vrx_elements_bytes(d.table) + n * (sizeof(*d.handles) + (w ? sizeof(*d.occupants) : 0)) : 0;
	printf("wall=%" PRIu64 " cpu=%" PRIu64 " setup=%" PRIu64 " plan=%" PRIu64 " retained=%zu\n", wall, cpu, setup, plan_ns, retained);
	for (unsigned k = 0; k < warm + frames; k++) {
		Result     *r = samples + k;
		Sample      a = r->ecs;
		Observation o = r->renderer;
		printf("step=%u changed=%u runs=%u migrated=%u replaced=%u fetched=%u tracking=%" PRIu64 " mutation=%" PRIu64 " query=%" PRIu64 " propagate=%" PRIu64 " extract=%" PRIu64 " publish=%" PRIu64 " project=%" PRIu64 " group=%" PRIu64 " pack=%" PRIu64 " record=%" PRIu64 " compile=%" PRIu64 " replay=%" PRIu64 " submit=%" PRIu64 " total=%" PRIu64 " packets=%u t1=%" PRIu64 " t2=%" PRIu64 " peak=%" PRIu64 " emitted=%u ids=%u image=%u\n",
		k + 1, a.changed, a.ranges, a.migrations, a.replacements, r->fetched, a.tracking, a.maintenance - a.tracking, a.query, a.propagation, r->extraction, r->publication, r->project, o.group, o.pack - o.group, o.record, o.compile, o.replay, o.submit, r->total, o.packets, o.t1, o.t2, o.peak, o.draws, o.ids, r->image);
	}
	api->fini();
	if (page)
		vrx_elements_release(d.table);
	free(d.handles);
	free(d.occupants);
	free(samples);
	free(s.items);
	free(s.vertices);
	free(s.indices);
	if (w)
		world_fini(w);
}
