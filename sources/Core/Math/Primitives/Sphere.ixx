export module Core:Math.Sphere;

import :Math.Vectors;
import :Math.Matrices;
import :Math.Primitive;

import stl.core;
import :Serialization;

export
{
	class sphere : public primitive
	{
	public:
		std::shared_ptr<primitive> clone() override;

		const primitive_types get_type() const override;

		sphere() = default;
		sphere(vec3 pos, float radius);

		float get_volume() const override;

		float get_surface_area() const;

		vec3 pos;
		float radius;

		vec3 get_min() override;

		vec3 get_max() override;

		void apply_transform(primitive::ptr p, mat4x4& m) override;

	private:
		SERIALIZE()
		{
			SAVE_PARENT(primitive);
			ar& NVP(pos)& NVP(radius);
		}
	};
}
