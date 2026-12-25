module Graphics:Occluder;
import Core;

SERIALIZE_IMPL(Occluder)
{
	ar& NVP(primitive);
	IF_LOAD()
		set_primitive(primitive);
}

bool Occluder::is_inside(const frustum& f)
{
 //   return true;

   if (!primitive) return true;

    return intersect(f, primitive_global.get()) != intersect_type::FullOut;
}

void Occluder::set_primitive(primitive::ptr primitive)
{
	this->primitive = primitive;
	if (primitive)
		primitive_global = primitive->clone();
}

void Occluder::apply_transform(mat4x4& t)
{
	if (primitive_global && primitive)
	{
		primitive_global->apply_transform(primitive, t);

		min = primitive_global->get_min();
		max = primitive_global->get_max();
		if (primitive_childs)
		{
			min = vec3::min(primitive_childs->get_min(), min);
			max = vec3::max(primitive_childs->get_max(), max);
		}
	}
}

vec3 Occluder::get_min()
{
	return min;
}

vec3 Occluder::get_max()
{
	return max;
}

bool Occluder::is_childs_inside(const frustum& f)
{
	return false;
}
