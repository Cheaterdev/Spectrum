module Core:Math.Plane;

import :Math.Vectors;
import :Math.Matrices;

plane::plane(vec3 n, vec3 p)
{
	this->n = n;
	this->d = -vec3::dot(n, p);
	origin = p;
}

plane::plane(vec3 n, float d)
{
	this->n = n;
	this->d = d;
	origin = -n * (*this)(vec3(0, 0, 0));
}

plane::plane(vec3 a, vec3 b, vec3 c)
{
	this->n = vec3::cross(a - b, a - c).normalize();
	this->d = -vec3::dot(n, a);
	origin = a;
}

void plane::normalize()
{
	float inverse_length = 1.0f / n.length();
	n *= inverse_length;
	d *= inverse_length;
}

float plane::operator()(const vec3& p) const
{
	return vec3::dot(n, p) + d;
}

void plane::apply_transform(const mat4x4& m)
{
	vec3 p = (-d / vec3::dot(n, n)) * n;
	n = (vec4(n, 0) * m).xyz;
	origin = (vec4(p, 1) * m).xyz;
	n.normalize();
	d = -vec3::dot(n, origin);
}

plane::operator vec4() const
{
	return vec4(n, d);
}
