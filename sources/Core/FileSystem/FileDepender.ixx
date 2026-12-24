export module Core:FileDepender;

import stl.core;

import :Serialization;
import :FileSystem;

export
{
	class ResourceFileDepender
	{
		struct Depender
		{
			std::filesystem::path file_name;
			std::filesystem::file_time_type modify_time;

			bool need_update() const;

			bool operator<(const Depender& r) const
			{
				return file_name < r.file_name;
			}
		private:
			SERIALIZE_DECL();
		};

		std::set<Depender> files;
	public:
		inline const std::set<Depender>& get_files() const { return files; }

		void add_depend(std::shared_ptr<File> _file);
		bool need_update() const;
		void clear();
	private:
		SERIALIZE_DECL();
	};
}
