export module Core:FileDepender;

import stl.core;

import :Serialization;
import :FileSystem;

export
{
	class resource_file_depender
	{
		struct depender
		{
			std::filesystem::path file_name;
			std::filesystem::file_time_type modify_time;

			bool need_update() const;

			bool operator<(const depender& r) const
			{
				return file_name < r.file_name;
			}
		private:
			SERIALIZE_DECL();
		};

		std::set<depender> files;
	public:
		inline const std::set<depender>& get_files() const { return files; }

		void add_depend(std::shared_ptr<file> _file);
		bool need_update() const;
		void clear();
	private:
		SERIALIZE_DECL();
	};
}
