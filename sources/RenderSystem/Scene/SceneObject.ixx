export module Graphics:SceneObject;

import Core;

import :Occluder;

export enum class ObjectType : int {Scene, Object, Mesh, MeshNode, Camera};

export class Scene;
export class SceneObject : public Tree<SceneObject, std::set<std::shared_ptr<SceneObject>>, Occluder>
{
	using ParentType = Tree<SceneObject, std::set<std::shared_ptr<SceneObject>>, Occluder>;

	protected:
		 bool need_update_layout = true;

	public:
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
