export module Core:Math.Primitive;

import :Math.Vectors;
import :Math.Matrices;

import stl.core;
import :Serialization;

export
{
	enum class primitive_types
	{
		sphere,
		aabb,
		frustum,
		unknown
	};

	class primitive
	{
	public:
		using ptr = std::shared_ptr<primitive>;

		virtual const primitive_types get_type() const;

		virtual float get_volume() const;

		virtual void combine(primitive*);
		virtual void combine(primitive*, mat4x4&);
		virtual void apply_transform(ptr, mat4x4&);
		virtual void set(primitive*, mat4x4&);

		virtual vec3 get_min() { return 0; }
		virtual vec3 get_max() { return 0; }
		virtual ~primitive() = default;
		virtual ptr clone() { return nullptr; }

	private:
		SERIALIZE() {}
	};
}
