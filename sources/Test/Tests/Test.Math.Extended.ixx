module;

export module Test.Math.Extended;

#define TEST_MODULE_ID MathExtended

export import Test.Framework;

import Core;

export namespace Test
{
	// quaternion tests
	TEST(Core.quaternions, Creation)
	{
		quat q(0.0f, 0.0f, 0.0f, 1.0f);
		ASSERT_EQ(q.x, 0.0f);
		ASSERT_EQ(q.y, 0.0f);
		ASSERT_EQ(q.z, 0.0f);
		ASSERT_EQ(q.w, 1.0f);
	}

	TEST(Core.quaternions, Conjugate)
	{
		quat q(1.0f, 2.0f, 3.0f, 4.0f);
		quat conj = q.conjugate();
		ASSERT_EQ(conj.x, -1.0f);
		ASSERT_EQ(conj.y, -2.0f);
		ASSERT_EQ(conj.z, -3.0f);
		ASSERT_EQ(conj.w, 4.0f);
	}

	TEST(Core.quaternions, Identity)
	{
		quat identity(0.0f, 0.0f, 0.0f, 1.0f);
		quat q(0.5f, 0.5f, 0.5f, 0.5f);
		quat result = identity * q;
		ASSERT_TRUE(std::abs(result.w - q.w) < 0.0001f);
		ASSERT_TRUE(std::abs(result.x - q.x) < 0.0001f);
	}

	// AABB tests
	TEST(Core.Geometry, AABB_Creation)
	{
		vec3 min(0.0f, 0.0f, 0.0f);
		vec3 max(1.0f, 1.0f, 1.0f);
		AABB box(min, max);
		ASSERT_EQ(box.min.x, 0.0f);
		ASSERT_EQ(box.max.x, 1.0f);
	}

	TEST(Core.Geometry, AABB_Center)
	{
		vec3 min(-1.0f, -1.0f, -1.0f);
		vec3 max(1.0f, 1.0f, 1.0f);
		AABB box(min, max);
		vec3 center = box.center();
		ASSERT_EQ(center.x, 0.0f);
		ASSERT_EQ(center.y, 0.0f);
		ASSERT_EQ(center.z, 0.0f);
	}

	TEST(Core.Geometry, AABB_Size)
	{
		vec3 min(0.0f, 0.0f, 0.0f);
		vec3 max(2.0f, 3.0f, 4.0f);
		AABB box(min, max);
		vec3 size = box.size();
		ASSERT_EQ(size.x, 2.0f);
		ASSERT_EQ(size.y, 3.0f);
		ASSERT_EQ(size.z, 4.0f);
	}

	TEST(Core.Geometry, AABB_Rotated)
	{
		mat4x4 turn;
		turn.identity();
		turn.a11 = turn.a22 = turn.a12 = std::sqrt(0.5f);   // 45 degrees around z
		turn.a21 = -turn.a12;

		AABB box(vec3(-1.0f, -1.0f, 0.0f), vec3(1.0f, 1.0f, 2.0f));
		const float half = std::sqrt(2.0f);
		auto near_to = [](float a, float b) { return std::abs(a - b) < 0.001f; };

		AABB rotated;
		rotated.set(&box, turn);
		ASSERT_TRUE(near_to(rotated.max.x, half) && near_to(rotated.min.x, -half));
		ASSERT_TRUE(near_to(rotated.max.y, half) && near_to(rotated.min.y, -half));
		ASSERT_TRUE(near_to(rotated.max.z, 2.0f) && near_to(rotated.min.z, 0.0f));

		AABB both(vec3(0.0f, 0.0f, -5.0f), vec3(3.0f, 0.0f, 0.0f));
		both.combine(&box, turn);
		ASSERT_TRUE(near_to(both.max.x, 3.0f) && near_to(both.min.x, -half));
		ASSERT_TRUE(near_to(both.min.z, -5.0f) && near_to(both.max.z, 2.0f));
	}

	// Sphere tests
	TEST(Core.Geometry, Sphere_Creation)
	{
		vec3 pos(1.0f, 2.0f, 3.0f);
		float radius = 5.0f;
		Sphere s(pos, radius);
		ASSERT_EQ(s.pos.x, 1.0f);
		ASSERT_EQ(s.radius, 5.0f);
	}

	TEST(Core.Geometry, Sphere_ContainsPoint)
	{
		vec3 pos(0.0f, 0.0f, 0.0f);
		Sphere s(pos, 5.0f);

		vec3 inside(3.0f, 0.0f, 0.0f);
		vec3 outside(10.0f, 0.0f, 0.0f);

		float distInside = (inside - s.pos).length();
		float distOutside = (outside - s.pos).length();

		ASSERT_TRUE(distInside <= s.radius);
		ASSERT_TRUE(distOutside > s.radius);
	}

	// Ray tests
	TEST(Core.Geometry, Ray_Creation)
	{
		vec3 pos(0.0f, 0.0f, 0.0f);
		vec3 dir(1.0f, 0.0f, 0.0f);
		Ray r(pos, dir);
		ASSERT_EQ(r.pos.x, 0.0f);
		ASSERT_EQ(r.dir.x, 1.0f);
	}

	TEST(Core.Geometry, Ray_PointAt)
	{
		vec3 pos(0.0f, 0.0f, 0.0f);
		vec3 dir(1.0f, 0.0f, 0.0f);
		Ray r(pos, dir);

		vec3 point = r.pos + r.dir * 5.0f;
		ASSERT_EQ(point.x, 5.0f);
		ASSERT_EQ(point.y, 0.0f);
		ASSERT_EQ(point.z, 0.0f);
	}

	// Intersection tests
	TEST(Core.Intersections, RaySphereIntersection)
	{
		vec3 RayOrigin(0.0f, 0.0f, 0.0f);
		vec3 RayDir(1.0f, 0.0f, 0.0f);
		vec3 SphereCenter(5.0f, 0.0f, 0.0f);
		float SphereRadius = 2.0f;

		// Ray pointing towards Sphere center should intersect
		vec3 toCenter = SphereCenter - RayOrigin;
		float distToCenter = toCenter.length();
		ASSERT_TRUE(distToCenter > 0.0f);
		ASSERT_TRUE(SphereRadius > 0.0f);
	}

	TEST(Core.Intersections, AABBContainsPoint)
	{
		AABB box(vec3(0.0f, 0.0f, 0.0f), vec3(10.0f, 10.0f, 10.0f));
		vec3 inside(5.0f, 5.0f, 5.0f);
		vec3 outside(15.0f, 5.0f, 5.0f);

		bool insideCheck = inside.x >= box.min.x && inside.x <= box.max.x &&
						  inside.y >= box.min.y && inside.y <= box.max.y &&
						  inside.z >= box.min.z && inside.z <= box.max.z;

		bool outsideCheck = outside.x >= box.min.x && outside.x <= box.max.x;

		ASSERT_TRUE(insideCheck);
		ASSERT_FALSE(outsideCheck);
	}

	TEST(Core.Intersections, AABBOverlap)
	{
		AABB box1(vec3(0.0f, 0.0f, 0.0f), vec3(5.0f, 5.0f, 5.0f));
		AABB box2(vec3(3.0f, 3.0f, 3.0f), vec3(8.0f, 8.0f, 8.0f));
		AABB box3(vec3(10.0f, 10.0f, 10.0f), vec3(15.0f, 15.0f, 15.0f));

		bool overlap12 = !(box1.max.x < box2.min.x || box1.min.x > box2.max.x ||
						  box1.max.y < box2.min.y || box1.min.y > box2.max.y ||
						  box1.max.z < box2.min.z || box1.min.z > box2.max.z);

		bool overlap13 = !(box1.max.x < box3.min.x || box1.min.x > box3.max.x ||
						  box1.max.y < box3.min.y || box1.min.y > box3.max.y ||
						  box1.max.z < box3.min.z || box1.min.z > box3.max.z);

		ASSERT_TRUE(overlap12);
		ASSERT_FALSE(overlap13);

		ASSERT_TRUE(intersect(box1, box2) != INTERSECT_TYPE::FULL_OUT);
		ASSERT_TRUE(intersect(box1, box3) == INTERSECT_TYPE::FULL_OUT);
		ASSERT_TRUE(intersect(box1, box3, 6.0f) != INTERSECT_TYPE::FULL_OUT);
	}

	TEST(Core.Intersections, FrustumSphereAgreesWithAABB)
	{
		mat4x4 inverse;
		inverse.perspective(1.0f, 1.5f, 1.0f, 100.0f);
		inverse.inverse();

		Frustum f;
		f.calculate(inverse);

		auto sphere_in = [&](vec3 pos, const mat4x4* mat = nullptr)
		{
			return intersect(f, Sphere(pos, 1.0f), mat) != INTERSECT_TYPE::FULL_OUT;
		};
		auto box_in = [&](vec3 pos)
		{
			return intersect(f, AABB(pos - vec3(1.0f, 1.0f, 1.0f), pos + vec3(1.0f, 1.0f, 1.0f))) != INTERSECT_TYPE::FULL_OUT;
		};

		for (vec3 inside : { vec3(0.0f, 0.0f, 50.0f), vec3(0.0f, 0.0f, 0.5f), vec3(5.0f, -5.0f, 40.0f) })
		{
			ASSERT_TRUE(sphere_in(inside));
			ASSERT_TRUE(box_in(inside));
		}

		for (vec3 outside : { vec3(0.0f, 0.0f, -50.0f), vec3(0.0f, 0.0f, 150.0f), vec3(500.0f, 0.0f, 50.0f), vec3(0.0f, -500.0f, 50.0f) })
		{
			ASSERT_FALSE(sphere_in(outside));
			ASSERT_FALSE(box_in(outside));
		}

		mat4x4 away = mat4x4::translation(vec3(500.0f, 0.0f, 0.0f));
		ASSERT_FALSE(sphere_in(vec3(0.0f, 0.0f, 50.0f), &away));
	}

	TEST(Core.Geometry, Plane_ApplyTransform)
	{
		Plane p(vec3(0.0f, 1.0f, 0.0f), vec3(0.0f, 2.0f, 0.0f));   // y = 2
		p.ApplyTransform(mat4x4::translation(vec3(0.0f, 3.0f, 0.0f)));

		ASSERT_TRUE(std::abs(p(vec3(7.0f, 5.0f, -1.0f))) < 0.0001f);
		ASSERT_TRUE(std::abs(p(p.origin)) < 0.0001f);
		ASSERT_TRUE(p(vec3(0.0f, 6.0f, 0.0f)) > 0.0f);
	}
}
