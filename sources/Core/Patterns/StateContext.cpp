module Core:StateContext;

import stl.core;
import :IdGenerator;

void context_generator::generate(state_context* context)
{
	context->local_id = generator.get();
	context->global_id = global_id++;
	context->owner = this;
}

void context_generator::free(state_context* context)
{
	generator.put(context->local_id);
}

void state_context::release()
{
	owner->free(this);
	owner = nullptr;
}
