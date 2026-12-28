#include "Surfaces.h"
#include "Spatials.h"
#include <math.h>

ECS_COMPONENT_DECLARE(Window);
ECS_COMPONENT_DECLARE(Texture);
ECS_COMPONENT_DECLARE(Camera2);
ECS_TAG_DECLARE(Views);

static void UpdateCameras(ecs_iter_t *it)
{
	const Position2 *positions  = ecs_field(it, Position2, 0);
	Camera2         *cameras    = ecs_field(it, Camera2, 1);
	const bool       positioned = ecs_field_is_set(it, 0);

	for (int i = 0; i < it->count; i++) {
		Camera2       *camera   = &cameras[i];
		const Viewport viewport = camera->viewport;
		camera->has_projection  = positioned && viewport.width > 0 && viewport.height > 0 && camera->zoom > 0;
		if (!camera->has_projection)
			continue;

		// Invert camera rotation, then scale to [-1, 1] and flip Y for clip space.
		const Position2 center = positions[i];
		const float     c      = cosf(camera->rotation);
		const float     s      = sinf(camera->rotation);
		const float     sx     = 2.0f * camera->zoom / viewport.width;
		const float     sy     = 2.0f * camera->zoom / viewport.height;

		float *m = camera->view_projection;
		m[0]     = sx * c;
		m[1]     = sy * s;
		m[2]     = 0;
		m[3]     = sx * s;
		m[4]     = -sy * c;
		m[5]     = 0;
		m[6]     = -(m[0] * center.x + m[3] * center.y);
		m[7]     = -(m[1] * center.x + m[4] * center.y);
		m[8]     = 1;
	}
}

void SurfacesImport(ecs_world_t *world)
{
	ECS_MODULE(world, Surfaces);
	ECS_IMPORT(world, Spatials);
	ECS_COMPONENT_DEFINE(world, Window);
	ECS_COMPONENT_DEFINE(world, Texture);
	ECS_COMPONENT_DEFINE(world, Camera2);
	ECS_TAG_DEFINE(world, Views);
	ecs_add_id(world, Views, EcsExclusive);
	ecs_add_id(world, Views, EcsPairIsTag);

	ECS_SYSTEM(world, UpdateCameras, EcsPostUpdate,
	[in] ?spatials.Position2,
	[inout] Camera2);
}
