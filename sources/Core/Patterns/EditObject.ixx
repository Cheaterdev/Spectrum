export module Core:EditObject;

import stl.core;

export
{
	class edit_container;

	class edit_object
	{
		friend class edit_container;
		edit_container* owner = nullptr;
		bool changed = false;
	protected:
		virtual void mark_changed();

		virtual void on_save();

		virtual ~edit_object();

	public:
		virtual void save();

		virtual bool is_changed()
		{
			return changed;
		}
	};

	class edit_container
	{
		std::set<edit_object*> objects;

	protected:
		virtual void save(edit_object* obj);
	public:
		void add(edit_object* obj);

		void remove(edit_object* obj);

		virtual bool prompt(edit_object* obj);
		void save_all(bool need_prompt = false);
	};
}
