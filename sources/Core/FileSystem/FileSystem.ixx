export module Core:FileSystem;

import :Utils;
import :Singleton;

import stl.core;

export
{
	struct File;

	class FileProvider
	{
	public:
		using ptr = s_ptr<FileProvider>;

		virtual ~FileProvider() = default;

		virtual std::string load_all(File*) = 0;
		virtual std::shared_ptr<File> get_file(std::filesystem::path) = 0;
		virtual std::shared_ptr<std::istream> create_stream(std::filesystem::path) = 0;

		// Where the file with this name is on disk, empty when this provider has none.
		virtual std::filesystem::path disk_path(const std::filesystem::path&) { return {}; }

		virtual bool save_data(std::filesystem::path, std::string) { return false; };

		virtual void iterate(std::filesystem::path, std::function<void(s_ptr<File>)> f, bool recursive) {};
		virtual void iterate_dirs(std::filesystem::path, std::function<void(std::filesystem::path)> f, bool recursive) {};

		virtual void on_change(const std::filesystem::path&, std::function<void()>) {};
		// TODO: save_file, get_file_info, iterate all files|dirs, streaming?
	};

	struct File
	{
		std::string load_all();
		std::shared_ptr<std::istream> get_new_stream();
		File(FileProvider* _provider, std::filesystem::path _file_name);

		using ptr = s_ptr<File>;
		std::filesystem::path file_name;
		std::filesystem::file_time_type edit_time;

		FileProvider* provider;
	};

	class FileSystem : public singleton<FileSystem>
	{
		std::vector<FileProvider::ptr> providers;
	public:
		void register_provider(FileProvider::ptr provider);

		// Callers that may run after something else already registered a provider (a second native one makes
		// iterate() visit every file twice).
		bool has_providers() const { return !providers.empty(); }

		virtual File::ptr get_file(std::filesystem::path);

		// A file's name is not always its path (MountedFolders). Code that needs the file itself asks here;
		// empty when no provider has it on disk.
		std::filesystem::path disk_path(const std::filesystem::path& name);
		void on_change(const std::filesystem::path& name, std::function<void()> f);

		virtual bool save_data(std::filesystem::path file_name, std::string data);

		template<class T>
		s_ptr<T> get_provider()
		{
			for (auto& p : providers)
			{
				auto r = std::dynamic_pointer_cast<T>(p);

				if (r)
					return r;
			}

			return nullptr;
		}

		virtual void iterate(std::filesystem::path path, std::function<void(File::ptr)> f, bool recursive);
		virtual void iterate_dirs(std::filesystem::path path, std::function<void(std::filesystem::path)> f, bool recursive);
	};

	class NativeFileProvider : public FileProvider
	{
	public:
		virtual std::string load_all(File*);

		virtual std::shared_ptr<File> get_file(std::filesystem::path dir);
		std::filesystem::path disk_path(const std::filesystem::path& name) override;
		virtual bool save_data(std::filesystem::path dir, std::string data);
		virtual void iterate(std::filesystem::path path, std::function<void(File::ptr)> f, bool recursive);
		virtual void iterate_dirs(std::filesystem::path, std::function<void(std::filesystem::path)> f, bool recursive);
		virtual void on_change(const std::filesystem::path&, std::function<void()>) override;
		virtual std::shared_ptr<std::istream> create_stream(std::filesystem::path);
	};

	struct NamedFolder
	{
		std::string name;
		std::filesystem::path folder;
		std::string files; // only the files whose names start with this
	};

	// Gives the files of folders on disk names inside other ones: with a folder named "shaders/sky", its sky.hlsl is
	// "shaders/sky/sky.hlsl". Files keep that name everywhere (shader cache keys, saved materials, includes), so
	// moving a folder changes none of them.
	// A file has one name: that of the deepest folder it is in, and of the first entry for that folder that takes it.
	// Several folders can share a name; the first that has the file is used.
	class MountedFolders : public FileProvider
	{
		struct Mount
		{
			std::string name;
			std::string folder;
			std::string files;
		};
		std::vector<Mount> mounts;
		NativeFileProvider disk;
	public:
		explicit MountedFolders(const std::vector<NamedFolder>& folders);

		// The name of a file on disk; empty if it has none.
		std::string name_of(const std::filesystem::path& file) const;

		std::string load_all(File*) override;
		std::shared_ptr<File> get_file(std::filesystem::path) override;
		std::shared_ptr<std::istream> create_stream(std::filesystem::path) override;
		std::filesystem::path disk_path(const std::filesystem::path& name) override;
	};

	// Reads lines of "name = folder" or "name = folder/files*", the folder relative to the list's own; '#' starts a
	// comment. Empty when there is no such file.
	std::vector<NamedFolder> read_folder_list(const std::filesystem::path& list);
}
