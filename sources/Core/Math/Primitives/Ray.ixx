export module Core:Math.Ray;

import :Math.Vectors;
import :Math.Plane;

import stl.core;
import :Serialization;

export
{
	class ray
	{
	public:
		vec3 pos;
		vec3 dir;

		ray(vec3 p, vec3 r);

		bool intersect(plane& p, vec3& res);

	private:
		ray();

		SERIALIZE()
		{
			ar& NVP(pos)& NVP(dir);
		}
	};
}
