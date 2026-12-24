export module Graphics:Occluder;

import Core;

export class occluder
{
	vec3 min;
	vec3 max;
    public:
     
		primitive::ptr primitive_global;
		primitive::ptr primitive_childs;

        virtual bool is_inside(const frustum& f);

		void set_primitive(primitive::ptr primitive);
		template<class T>
		void calculate_childs(const T &container)
		{
			if (container.empty()) return;

			if (!primitive_childs)
				primitive_childs = std::make_shared<AABB>();

			auto it = container.begin();
			((AABB*)primitive_childs.get())->set((*it)->primitive_global.get());

			for (; it != container.end(); ++it)
			{
				if((*it)->resizes_parent)
				primitive_childs->combine((*it)->primitive_global.get());

			}

			min = primitive_childs->get_min();
			max = primitive_childs->get_max();
			if (primitive_global)
			{
				min = vec3::min(primitive_global->get_min(), min);
				max = vec3::max(primitive_global->get_max(), max);
			}
		}
		void apply_transform(mat4x4 & t);

		vec3 get_min();

		vec3 get_max();

	
		/*

		vec3 get_childs_min()
		{
			return primitive_childs->get_min();
		}

		vec3 get_childs_max()
		{
			return primitive_childs->get_max();
		}

		*/
		/*


		bool is_inside(const frustum& f)
		{
			 if (!primitive)
				 return true;

			return intersect(f, primitive.get(), global_transform) != intersect_type::FullOut;

		}*/
		bool is_childs_inside(const frustum& f);


    private:
		primitive::ptr primitive;

		SERIALIZE_DECL();
};


// REGISTER_TYPE(occluder);