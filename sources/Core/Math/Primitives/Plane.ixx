export module Core:Math.Plane;

import :Math.Vectors;
import :Math.Matrices;

import stl.core;
import :Serialization;

export
{
	class plane
	{
	public:
		plane() = default;
		plane(vec3 n, vec3 p);
		plane(vec3 n, float d);
		plane(vec3 a, vec3 b, vec3 c);

		void normalize();
		float operator()(const vec3& p) const;
		void apply_transform(const mat4x4& m);

		operator vec4() const;
		vec3 n;
		float d;

		vec3 origin;

	private:
		SERIALIZE()
		{
			ar& NVP(n)& NVP(d)& NVP(origin);
		}
	};
}
