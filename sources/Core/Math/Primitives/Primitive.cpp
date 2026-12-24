module Core:Math.Primitive;

import :Math.Vectors;
import :Math.Matrices;

const primitive_types primitive::get_type() const
{
	return primitive_types::unknown;
}

float primitive::get_volume() const
{
	return 0;
}

void primitive::combine(primitive*)
{
}

void primitive::combine(primitive*, mat4x4&)
{
}

void primitive::apply_transform(ptr, mat4x4&)
{
}

void primitive::set(primitive*, mat4x4&)
{
}

REGISTER_TYPE_AS(primitive, "Primitive")
CEREAL_FORCE_REGISTER(primitive);
