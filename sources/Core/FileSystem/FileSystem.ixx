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
		virtual bool save_data(std::filesystem::path dir, std::string data);
		virtual void iterate(std::filesystem::path path, std::function<void(File::ptr)> f, bool recursive);
		virtual void iterate_dirs(std::filesystem::path, std::function<void(std::filesystem::path)> f, bool recursive);
		virtual void on_change(const std::filesystem::path&, std::function<void()>) override;
		virtual std::shared_ptr<std::istream> create_stream(std::filesystem::path);
	};
}
