/* An application with one observable operation and no rendering inputs. */
#include <vrx/vrx_work.h>

static bool valid(const work_operation *op)
{
	return op->event_count == 1;
}

static work_support classify(const void *context, const work_operation *op)
{
	(void)context;
	return (work_support){true, op->id};
}

int main(void)
{
	const int       event   = 42;
	work_record     record  = {0};
	work_operation  op      = {.id = 7, .function = &event, .records = &record, .record_count = 1, .events = &event, .event_count = 1};
	work_program    program = {.operations = &op, .operation_count = 1, .valid = valid};
	work_profile    profile = {.capacity = 1, .binding_supported = true, .classify = classify};
	work_plan       plan;
	work_diagnostic result = work_compile(&program, (work_binding){0}, profile, &plan);
	bool            ok     = result.status == WORK_OK && plan.step_count == 1 && plan.steps[0].operation == &op &&
	          plan.batch_count == 1 && plan.batches[0].batch_class == op.id;
	work_plan_fini(&plan);
	bool cleared = !plan.steps && !plan.step_count && !plan.outputs && !plan.output_count &&
	               !plan.sources && !plan.source_count && !plan.dependencies && !plan.dependency_count &&
	               !plan.batches && !plan.batch_count;
	return ok && cleared ? 0 : 1;
}
