module Core:Math.Frustum;

import :Math.Vectors;
import :Math.Matrices;
import :Math.Plane;

vec3 frustum::get_min()
{
	vec3 min = global_points[0];

	for (auto& point : global_points)
		min = vec3::min(min, point);

	return min;
}

mat4x4 frustum::get_transform() const
{
	return inverse_mat;
}

vec3 frustum::get_max()
{
	vec3 max = global_points[0];

	for (auto& point : global_points)
		max = vec3::max(max, point);

	return max;
}

const primitive_types frustum::get_type() const
{
	return primitive_types::frustum;
}

plane& frustum::get_frustum_plane(planes plane)
{
	return p[plane];
}

const plane& frustum::get_frustum_plane(planes plane) const
{
	return p[plane];
}

void frustum::normalize()
{
	for (int i = 0; i < planes::Count; ++i)
		p[i].normalize();
}

void frustum::calculate(const mat4x4& mat)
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

	p[0] = plane(global_points[0], global_points[1], global_points[2]);
	p[1] = plane(global_points[6], global_points[7], global_points[5]);
	p[2] = plane(global_points[2], global_points[6], global_points[4]);
	p[3] = plane(global_points[7], global_points[3], global_points[5]);
	p[4] = plane(global_points[2], global_points[3], global_points[6]);
	p[5] = plane(global_points[1], global_points[0], global_points[4]);
}

std::shared_ptr<primitive> frustum::clone()
{
	return std::shared_ptr<primitive>(new frustum(*this));
}

REGISTER_TYPE_AS(frustum, "Frustum")
CEREAL_REGISTER_POLYMORPHIC_RELATION(primitive, frustum)
CEREAL_FORCE_REGISTER(frustum);
CEREAL_FORCE_REGISTER_RELATION(primitive, frustum);
