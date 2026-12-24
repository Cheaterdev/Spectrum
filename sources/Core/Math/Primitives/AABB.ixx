export module Core:Math.AABB;

import :Math.Vectors;
import :Math.Matrices;
import :Math.Primitive;

import stl.core;
import :Serialization;

export
{
	class AABB : public primitive
	{
	public:
		vec3 min, max;

		AABB() = default;
		AABB(vec3 min, vec3 max) : min(min), max(max) {}
		AABB(primitive* other);
		AABB(std::function<vec3(uint)> functor, unsigned int size);

		void set(primitive* other);

		vec3 center() const { return (min + max) * 0.5f; }
		vec3 size() const { return max - min; }

		std::shared_ptr<primitive> clone() override;
		const primitive_types get_type() const override;
		float get_volume() const override;
		void set(primitive* other, mat4x4& m) override;

		vec3 get_min() override;
		vec3 get_max() override;
		void combine(primitive* other) override;
		void combine(primitive* other, mat4x4& m) override;
		void apply_transform(ptr r, mat4x4& mi) override;
	private:
		SERIALIZE()
		{
			SAVE_PARENT(primitive);
			ar& NVP(min)& NVP(max);
		}
	};
}
