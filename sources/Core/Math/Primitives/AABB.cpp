module Core:Math.AABB;

import :Math.Vectors;
import :Math.Matrices;

namespace
{
	// The box around all eight transformed corners: under a rotation the two extreme ones are not enough.
	AABB transformed(vec3 min, vec3 max, const mat4x4& m)
	{
		return AABB([&](uint i)
		{
			return vec3(i & 1 ? max.x : min.x, i & 2 ? max.y : min.y, i & 4 ? max.z : min.z) * m;
		}, 8);
	}
}

AABB::AABB(primitive* other) : min(other->get_min()), max(other->get_max())
{
}

AABB::AABB(std::function<vec3(uint)> functor, uint size) : min(functor(0)), max(min)
{
	for (uint i = 1; i < size; i++)
	{
		vec3 pos = functor(i);
		min = vec3::min(min, pos);
		max = vec3::max(max, pos);
	}
}

const primitive_types AABB::get_type() const
{
	return primitive_types::aabb;
}

float AABB::get_volume() const
{
	vec3 size = max - min;
	return size.x * size.y * size.z;
}

void AABB::set(primitive* other)
{
	min = other->get_min();
	max = other->get_max();
}

void AABB::set(primitive* other, mat4x4& m)
{
	const AABB box = transformed(other->get_min(), other->get_max(), m);
	min = box.min;
	max = box.max;
}

vec3 AABB::get_min()
{
	return min;
}

vec3 AABB::get_max()
{
	return max;
}

void AABB::combine(primitive* other)
{
	min = vec3::min(min, other->get_min());
	max = vec3::max(max, other->get_max());
}

void AABB::combine(primitive* other, mat4x4& m)
{
	const AABB box = transformed(other->get_min(), other->get_max(), m);
	min = vec3::min(min, box.min);
	max = vec3::max(max, box.max);
}

void AABB::apply_transform(ptr primitive, mat4x4& mi)
{
	set(primitive.get(), mi);
}

std::shared_ptr<primitive> AABB::clone()
{
	return std::make_shared<AABB>(*this);
}

REGISTER_TYPE(AABB)
CEREAL_REGISTER_POLYMORPHIC_RELATION(primitive, AABB)
CEREAL_FORCE_REGISTER(AABB);
CEREAL_FORCE_REGISTER_RELATION(primitive, AABB);
