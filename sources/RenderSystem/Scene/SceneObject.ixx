export module Graphics:SceneObject;

import Core;

import :Occluder;

export enum class ObjectType : int {Scene, Object, Mesh, MeshNode, Camera};

export class Scene;
export class SceneObject : public Tree<SceneObject, std::set<std::shared_ptr<SceneObject>>, Occluder>
{
	using ParentType = Tree<SceneObject, std::set<std::shared_ptr<SceneObject>>, Occluder>;

    protected:
    //    SceneObject* parent;
      //   bool recalculate_aabb=true;
		 bool need_update_layout = true;

    public:
		//occluder childs_occluder;
		mat4x4 local_transform;
		bool resizes_parent = true;
        void set_local_transform(mat4x4& transform);

		void update_layout();
        mat4x4 global_transform;
        using ptr = s_ptr<SceneObject>;
        using wptr = w_ptr<SceneObject>;
		Scene *scene = nullptr;
    public:
        virtual std::wstring get_name() const override;

        SceneObject();
        std::wstring name;
        virtual ObjectType get_type();

        virtual ~SceneObject();
        std::shared_ptr<SceneObject> find_by_name(std::wstring name);

        virtual bool update_transforms();
       

      /*  virtual void calculate_size()
        {
            if (!recalculate_aabb)
                return;

  
			for (auto& c : childs)
                c->calculate_size();

			calculate_childs(childs);
			recalculate_aabb = false;
//			std::get<occluder>(*this).
			/*
            if (childs.size())
            {
                if (primitive)
                    ((AABB*)childs_occluder.primitive.get())->set(primitive.get());
                else
                    ((AABB*)childs_occluder.primitive.get())->set((*childs.begin())->childs_occluder.primitive.get());

                for (auto& c : childs)
                    childs_occluder.primitive->combine(c->childs_occluder.primitive.get(), c->local_transform);
            }

            else
            {
                if (primitive)
                    ((AABB*)childs_occluder.primitive.get())->set(primitive.get());
                else
                {
                    ((AABB*)childs_occluder.primitive.get())->min = { 0, 0, 0 };
                    ((AABB*)childs_occluder.primitive.get())->max = { 0, 0, 0 };
                }
            }
        }
*/
		virtual void on_add(SceneObject* parent) override;
		virtual void on_remove() override;

    private:
        SERIALIZE()
        {
            IF_LOAD()
                remove_all();

            ar& NVP(name)&NVP(local_transform)&NVP(real_childs);

            SAVE_PARENT(Occluder);

            IF_LOAD()
            {
                childs.insert(real_childs.begin(), real_childs.end());

                for (auto& c : childs)
                {
                    c->on_add(this);
                    BaseTree::added_child(c.get());
                }
            }
        }
};
/*
class SceneTree
{

	vec3 min;
	vec3 max;
	vec3 size;// = max - min;

	std::array<SceneTree*,6> childs;
public:

	/*
	void begin();

	void end();
	*


	void add_object(vec3 min, vec3 max)
	{
		vec3 local_min=min-this->min;
		vec3 local_max = max - this->min;


		if (local_max.x < size.x/2)
			childs[0]->add_object(min,max);
		else if (local_min.x > size.x/2)
			childs[1]->add_object(min, max);
		else if (local_max.y < size.y / 2)
			childs[2]->add_object(min, max);
		else if (local_min.y > size.y / 2)
			childs[3]->add_object(min, max);
		else if (local_max.z < size.z / 2)
			childs[4]->add_object(min, max);
		else if (local_min.z > size.z / 2)
			childs[5]->add_object(min, max);

	}

};*/