import Graphics;
import Core;
import HAL;

void SceneObject::set_local_transform(mat4x4& transform)
{
	local_transform = transform;

	update_layout();
}

void SceneObject::update_layout()
{
	need_update_layout = true;
	SceneObject* p = parent;

	while (p && !p->need_update_layout)
	{
		p->need_update_layout = true;
		p = p->parent;
	}
}

std::wstring SceneObject::get_name() const
{
	return name;
}

SceneObject::~SceneObject()
{
}

ObjectType SceneObject::get_type()
{
	return ObjectType::Object;
}

std::shared_ptr<SceneObject> SceneObject::find_by_name(std::wstring name)
{
	if (name == this->name) return get_ptr();

	for (auto& c : childs)
	{
		auto res = c->find_by_name(name);

		if (res) return res;
	}

	return nullptr;
}

bool SceneObject::update_transforms()
{
	mat4x4 new_transform;

	if (parent)
		new_transform = local_transform * parent->global_transform;
	else
		new_transform = local_transform;

	bool changed = global_transform != new_transform;

	global_transform = new_transform;

	for (auto& c : childs)
	{
		if (changed)
			c->need_update_layout = true;

		c->update_transforms();
	}

	if (changed)
	{
		apply_transform(global_transform);
	}

	calculate_childs(childs);

	return changed;
}

SceneObject::SceneObject()
{
	local_transform.identity();
	global_transform.identity();
	parent = nullptr;
}

 void SceneObject::on_add(SceneObject* parent)
{
	ParentType::on_add(parent);
	auto scene = parent->scene;
	if (scene)
	{
		iterate([scene](SceneObject * object)
	{
			object->scene = scene;
			scene->on_element_add(object);
		return true;
	});
	}
	update_layout();
}

 void SceneObject::on_remove()
{
	 if (scene)
	{
		iterate([this](SceneObject * object)
		{
				scene->on_element_remove(object);
				object->scene = nullptr;

			return true;
		});
	}

	 scene = nullptr;
	ParentType::on_remove();
}
