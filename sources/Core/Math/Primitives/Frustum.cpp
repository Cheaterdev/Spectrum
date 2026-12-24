module Core:Math.Frustum;

import :Math.Vectors;
import :Math.Matrices;
import :Math.Plane;

vec3 Frustum::get_min()
{
	vec3 min = global_points[0];

	for (auto& point : global_points)
		min = vec3::min(min, point);

	return min;
}

mat4x4 Frustum::get_transform() const
{
	return inverse_mat;
}

vec3 Frustum::get_max()
{
	vec3 max = global_points[0];

	for (auto& point : global_points)
		max = vec3::max(max, point);

	return max;
}

const primitive_types Frustum::get_type() const
{
	return primitive_types::frustum;
}

Plane& Frustum::GetFrustumPlane(planes plane)
{
	return p[plane];
}

const Plane& Frustum::GetFrustumPlane(planes plane) const
{
	return p[plane];
}

void Frustum::normalize()
{
	for (int i = 0; i < planes::COUNT; ++i)
		p[i].normalize();
}

void Frustum::calculate(const mat4x4& mat)
{
	inverse_mat = mat;
	inverse_mat.inverse();

	vec3 local_points[] =
	{
		{ -1, -1, 1 },   // 0
		{ 1, -1, 1 },    // 1
		{ -1, 1, 1 },    // 2
		{ 1, 1, 1 },     // 3

		{ -1, -1, 0 },   // 4
		{ 1, -1, 0 },    // 5
		{ -1, 1, 0 },    // 6
		{ 1, 1, 0 }      // 7
	};

	//      6---7
	//     /|  /|
	//    / 4-/-5
	//   / / / /
	//  2---3 /
	//  |/  |/
	//  0---1
	for (unsigned int i = 0; i < 8; i++)
	{
		vec4 t = vec4(local_points[i].x, local_points[i].y, local_points[i].z, 1) * mat;
		global_points[i] = vec3(t.xyz) / t.w;
	}

	p[0] = Plane(global_points[0], global_points[1], global_points[2]);
	p[1] = Plane(global_points[6], global_points[7], global_points[5]);
	p[2] = Plane(global_points[2], global_points[6], global_points[4]);
	p[3] = Plane(global_points[7], global_points[3], global_points[5]);
	p[4] = Plane(global_points[2], global_points[3], global_points[6]);
	p[5] = Plane(global_points[1], global_points[0], global_points[4]);
}

std::shared_ptr<Primitive> Frustum::clone()
{
	return std::shared_ptr<Primitive>(new Frustum(*this));
}

REGISTER_TYPE(Frustum)
CEREAL_REGISTER_POLYMORPHIC_RELATION(Primitive, Frustum)
CEREAL_FORCE_REGISTER(Frustum);
CEREAL_FORCE_REGISTER_RELATION(Primitive, Frustum);
