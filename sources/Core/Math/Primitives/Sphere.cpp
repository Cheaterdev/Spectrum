module Core:Math.Sphere;

import :Math.Constants;
import :Math.Vectors;
import :Math.Matrices;
import :Math.Primitive;

std::shared_ptr<primitive> sphere::clone()
{
	return std::shared_ptr<primitive>(new sphere(*this));
}

const primitive_types sphere::get_type() const
{
	return primitive_types::sphere;
}

float sphere::get_volume() const
{
	const float volume_factor = 4.0f / 3.0f * math::pi;
	return volume_factor * radius * radius * radius;
}

vec3 sphere::get_min()
{
	return pos - vec3(radius, radius, radius);
}

vec3 sphere::get_max()
{
	return pos + vec3(radius, radius, radius);
}

void sphere::apply_transform(primitive::ptr p, mat4x4& m)
{
	// The scale in `m` is not supported: the radius stays as it is.
	pos = static_cast<sphere*>(p.get())->pos * m;
}

sphere::sphere(vec3 pos, float radius)
{
	this->pos = pos;
	this->radius = radius;
}

float sphere::get_surface_area() const
{
	const float area_factor = 4.0f * math::pi;
	return area_factor * radius * radius;
}

REGISTER_TYPE_AS(sphere, "Sphere")
CEREAL_REGISTER_POLYMORPHIC_RELATION(primitive, sphere)
CEREAL_FORCE_REGISTER(sphere);
CEREAL_FORCE_REGISTER_RELATION(primitive, sphere);
