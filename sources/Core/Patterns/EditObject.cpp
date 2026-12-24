module Core:EditObject;

import stl.core;

void edit_object::save()
{
	on_save();
}

edit_object::~edit_object()
{
	if (owner)
		owner->remove(this);
}

void edit_object::on_save()
{
	changed = false;
}

void edit_object::mark_changed()
{
	changed = true;
}

void edit_container::save_all(bool need_prompt)
{
	for (auto f : objects)
	{
		if (f->changed)
			if (!need_prompt || prompt(f))
			{
				save(f);
			}
	}
}

bool edit_container::prompt(edit_object*)
{
	return true;
}

void edit_container::remove(edit_object* obj)
{
	objects.erase(obj);
}

void edit_container::add(edit_object* obj)
{
	objects.insert(obj);
}

void edit_container::save(edit_object*)
{
}
