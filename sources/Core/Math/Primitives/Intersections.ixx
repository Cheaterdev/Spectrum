export module Core:Math.Intersections;

import :Math.Matrices;
import :Math.Primitive;

import stl.core;

import :Math.AABB;
import :Math.Frustum;
import :Math.Sphere;

export
{
	enum class intersect_type
	{
		FullOut = 0,
		FullIn = 1,
		Near = 2
	};

	intersect_type intersect(const frustum& f, const sphere& s, const mat4x4* mat = nullptr);
	intersect_type intersect(const frustum& f, const AABB& aabb, const mat4x4* mat = nullptr);
	intersect_type intersect(const AABB& aabb1, const AABB& aabb2, float threshold = 0.0f);
	intersect_type intersect(const frustum& f, const primitive* primitive, const mat4x4* mat = nullptr);

	template<class T>
	std::shared_ptr<primitive> get_best_primitive(T& functor, unsigned int size)
	{
		std::shared_ptr<AABB> aabb(new AABB(functor, size));
		return aabb;
	}
}
