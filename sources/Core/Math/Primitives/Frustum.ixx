export module Core:Math.Frustum;

import :Math.Vectors;
import :Math.Matrices;
import :Math.Primitive;
import :Math.Plane;

import stl.core;
import :Serialization;

export
{
	class frustum : public primitive
	{
		vec3 global_points[8];
		mat4x4 inverse_mat;
	public:
		std::shared_ptr<primitive> clone() override;
		mat4x4 get_transform() const;

		vec3 get_max() override;
		vec3 get_min() override;
		const primitive_types get_type() const override;
		void normalize();
		void calculate(const mat4x4& inverse_mat);

		enum planes
		{
			Near,
			Far,
			Left,
			Right,
			Top,
			Bottom,

			Count
		};

		plane& get_frustum_plane(planes plane);
		const plane& get_frustum_plane(planes plane) const;
	protected:
		plane p[planes::Count];

	private:
		SERIALIZE()
		{
			SAVE_PARENT(primitive);
			ar& NVP(global_points)& NVP(inverse_mat)& NVP(p);
		}
	};
}
