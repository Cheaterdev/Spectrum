module Core:FileSystem;

import stl.core;
import :Log;
import :Utils;
import :Application;

// ---- file -------------------------------------------------------------------

File::File(FileProvider* _provider, std::filesystem::path _file_name)
	: provider(_provider), file_name(_file_name)
{
}

std::shared_ptr<std::istream> File::get_new_stream()
{
	return provider->create_stream(file_name);
}

std::string File::load_all()
{
	return provider->load_all(this);
}

// ---- FileSystem -------------------------------------------------------------

void FileSystem::register_provider(FileProvider::ptr provider)
{
	providers.push_back(provider);
}

std::shared_ptr<File> FileSystem::get_file(std::filesystem::path name)
{
	std::shared_ptr<File> result;

	for (decltype(providers.size()) i = 0; i < providers.size(); i++)
	{
		result = providers[i]->get_file(name);

		if (result)
			break;
	}

	return result;
}

std::filesystem::path FileSystem::disk_path(const std::filesystem::path& name)
{
	for (auto& p : providers)
		if (auto path = p->disk_path(name); !path.empty())
			return path;

	return {};
}

void FileSystem::on_change(const std::filesystem::path& name, std::function<void()> f)
{
	const auto path = disk_path(name);
	get_provider<NativeFileProvider>()->on_change(path.empty() ? name : path, std::move(f));
}

bool FileSystem::save_data(std::filesystem::path file_name, std::string data)
{
	for (auto& p : providers)
	{
		if (p->save_data(file_name, data))
			return true;
	}

	return false;
}

void FileSystem::iterate(std::filesystem::path path, std::function<void(File::ptr)> f, bool recursive)
{
	for (auto& p : providers)
		p->iterate(path, f, recursive);
}

void FileSystem::iterate_dirs(std::filesystem::path path, std::function<void(std::filesystem::path)> f, bool recursive)
{
	for (auto& p : providers)
		p->iterate_dirs(path, f, recursive);
}

// ---- MountedFolders ---------------------------------------------------------

MountedFolders::MountedFolders(const std::vector<NamedFolder>& folders)
{
	for (auto& f : folders)
	{
		// "." and "shaders/.": the folder's files are directly in that one.
		std::string name = (std::filesystem::path(f.name) / "").lexically_normal().generic_string();
		mounts.push_back({ name == "." ? "" : name, f.folder.lexically_normal().generic_string() + "/", f.files });
	}
}

std::string MountedFolders::name_of(const std::filesystem::path& file) const
{
	const std::string path = file.lexically_normal().generic_string();

	const Mount* found = nullptr;
	for (auto& m : mounts)
		if (path.starts_with(m.folder) && path.compare(m.folder.size(), m.files.size(), m.files) == 0
			&& (!found || m.folder.size() > found->folder.size()))
			found = &m;

	return found ? found->name + path.substr(found->folder.size()) : std::string{};
}

std::filesystem::path MountedFolders::disk_path(const std::filesystem::path& file_name)
{
	const std::string name = file_name.lexically_normal().generic_string();

	for (auto& m : mounts)
	{
		if (!name.starts_with(m.name))
			continue;

		std::error_code ec;
		std::filesystem::path path = m.folder + name.substr(m.name.size());
		if (std::filesystem::is_regular_file(path, ec) && name_of(path) == name)
			return path;
	}

	return {};
}

std::shared_ptr<File> MountedFolders::get_file(std::filesystem::path file_name)
{
	const auto path = disk_path(file_name);
	auto on_disk = path.empty() ? nullptr : disk.get_file(path);
	if (!on_disk)
		return nullptr;

	auto result = std::make_shared<File>(this, file_name);
	result->edit_time = on_disk->edit_time;
	return result;
}

std::string MountedFolders::load_all(File* info)
{
	File on_disk(&disk, disk_path(info->file_name));
	return disk.load_all(&on_disk);
}

std::shared_ptr<std::istream> MountedFolders::create_stream(std::filesystem::path file_name)
{
	return disk.create_stream(disk_path(file_name));
}

std::vector<NamedFolder> read_folder_list(const std::filesystem::path& list)
{
	auto trim = [](std::string s)
	{
		const char* spaces = " \t\r";
		s.erase(0, s.find_first_not_of(spaces));
		s.erase(s.find_last_not_of(spaces) + 1);
		return s;
	};

	std::vector<NamedFolder> result;
	std::ifstream file(list);
	for (std::string line; std::getline(file, line); )
	{
		line = trim(line.substr(0, line.find('#')));
		if (line.empty())
			continue;

		const size_t equals = line.find('=');
		NamedFolder entry;
		if (equals != std::string::npos)
			entry = { trim(line.substr(0, equals)), trim(line.substr(equals + 1)) };

		if (entry.name.empty() || entry.folder.empty())
		{
			Log::get() << Log::level_error << list.string() << ": expected \"name = folder\", found \"" << line << "\"" << Log::endl;
			continue;
		}

		if (auto files = entry.folder.filename().string(); files.ends_with('*'))
		{
			entry.files = files.substr(0, files.size() - 1);
			entry.folder = entry.folder.parent_path();
		}

		entry.folder = (list.parent_path() / entry.folder).lexically_normal();
		result.push_back(std::move(entry));
	}
	return result;
}

// ---- NativeFileProvider ---------------------------------------------------

std::filesystem::path NativeFileProvider::disk_path(const std::filesystem::path& name)
{
	std::error_code ec;
	return std::filesystem::exists(name, ec) ? name : std::filesystem::path{};
}

std::string NativeFileProvider::load_all(File* info)
{
	std::string result;

	std::filesystem::path file_path(info->file_name);
	std::filesystem::path abs_path = std::filesystem::absolute(file_path);

	std::ifstream file(abs_path.c_str(), std::ios::in | std::ios::binary);

	if (!file.is_open())
	{
		char data[256];
		strerror_s(data, 256, current_errno());
		Log::get() << "No file found: " << info->file_name << " " << data << Log::endl;
		return result;
	}

	std::streampos current_position = file.tellg();
	file.seekg(0, std::ios::end);
	std::streampos ending_position = file.tellg();
	file.seekg(current_position);
	result.resize(static_cast<size_t>(ending_position - current_position));
	file.read(const_cast<char*>(result.data()), result.size());
	file.close();
	return result;
}

// A single dedicated thread polls every registered file/dir for mtime changes.
// Not one thread_pool task per watcher: with enough watchers those exhaust the
// pool, and later watchers (and any other pool work) never start.
namespace
{
	struct FileWatcher
	{
		struct Entry
		{
			std::filesystem::path            parent;
			std::filesystem::path            filename;   // empty ⇒ directory watch
			bool                             is_dir = false;
			std::function<void()>            callback;
			std::filesystem::file_time_type  last = std::filesystem::file_time_type::min();
		};

		std::mutex          mutex;
		std::vector<Entry>  entries;
		std::atomic<bool>   started{ false };

		static FileWatcher& get()
		{
			static FileWatcher* instance = new FileWatcher(); // intentionally leaked: outlives statics
			return *instance;
		}

		void add(const std::filesystem::path& path, std::function<void()> f)
		{
			Entry e;
			e.callback = std::move(f);

			std::error_code ec;
			if (std::filesystem::is_directory(path, ec) && !ec)
			{
				e.is_dir = true;
				e.parent = path;
			}
			else
			{
				e.parent   = path.parent_path();
				e.filename = path.filename();

				std::error_code ec2;
				auto t = std::filesystem::last_write_time(e.parent / e.filename, ec2);
				if (!ec2)
					e.last = t;
			}

			Log::get() << "watching " << path << Log::endl;

			{
				std::lock_guard<std::mutex> g(mutex);
				entries.push_back(std::move(e));
			}

			// Lazily start the single polling thread on first registration.
			if (!started.exchange(true))
				std::thread(&FileWatcher::run, this).detach();
		}

		void run()
		{
			using namespace std::chrono_literals;

			// Watchers are registered from inside the Application constructor,
			// which runs *before* singleton sets its ptr — so is_good() is false at
			// startup. Don't exit on that transient false: only stop once the app has
			// come up and then been torn down (is_good() false again == real shutdown).
			bool ever_good = false;

			while (true)
			{
				bool good = Application::is_good();
				if (good)
					ever_good = true;
				else if (ever_good)
					break; // app shut down

				if (!good)
				{
					std::this_thread::sleep_for(200ms); // still starting up — idle
					continue;
				}

				std::vector<std::function<void()>> fire;

				{
					std::lock_guard<std::mutex> g(mutex);
					for (auto& e : entries)
					{
						std::error_code ec;
						if (e.is_dir)
						{
							// Directory watch: fire if any regular file changed mtime.
							auto newest = e.last;
							bool changed = false;
							for (auto& it : std::filesystem::directory_iterator(e.parent, ec))
							{
								if (ec) break;
								if (!it.is_regular_file()) continue;
								std::error_code ect;
								auto t = std::filesystem::last_write_time(it.path(), ect);
								if (ect) continue;
								if (t > newest)
								{
									newest = t;
									changed = true;
								}
							}
							if (changed)
							{
								e.last = newest;
								fire.push_back(e.callback);
							}
						}
						else
						{
							auto t = std::filesystem::last_write_time(e.parent / e.filename, ec);
							if (!ec && t != e.last)
							{
								e.last = t;
								fire.push_back(e.callback);
							}
						}
					}
				}

				// Fire outside the lock so a callback may register new watches.
				for (auto& cb : fire)
				{
					try
					{
						cb();
					}
					catch (const std::exception& ex)
					{
						Log::get() << Log::level_error << "on_change callback: " << ex.what() << Log::endl;
					}
					catch (...)
					{
						Log::get() << Log::level_error << "on_change callback threw" << Log::endl;
					}
				}

				std::this_thread::sleep_for(200ms); // polling interval
			}
		}
	};
}

void NativeFileProvider::on_change(const std::filesystem::path& path, std::function<void()> f)
{
	FileWatcher::get().add(path, std::move(f));
}

std::shared_ptr<File> NativeFileProvider::get_file(std::filesystem::path file_name)
{
	std::error_code ec;

	if (std::filesystem::exists(file_name, ec))
	{
		auto result = std::make_shared<File>(this, file_name);
		result->edit_time = std::filesystem::last_write_time(file_name, ec);
		if (!ec)
			return result;
	}

	if (ec)
		Log::get() << Log::level_error << "file: " << file_name << " msg:" << ec.message() << Log::endl;

	return nullptr;
}

std::shared_ptr<std::istream> NativeFileProvider::create_stream(std::filesystem::path file_name)
{
	return std::shared_ptr<std::istream>(new std::ifstream(file_name, std::ios::binary), [](std::istream* str)
	{
		((std::ifstream*)str)->close();
		delete str;
	});
}

bool NativeFileProvider::save_data(std::filesystem::path file_name, std::string data)
{
	std::error_code ec;   // a folder that cannot be made shows up as a file that cannot be opened
	const std::filesystem::path parent_dir = file_name.parent_path();

	if (!parent_dir.empty())
		std::filesystem::create_directories(parent_dir, ec);

	std::ofstream file(file_name, std::ios::out | std::ios::binary);
	file.write(data.data(), data.size());
	file.close();

	if (!file)
	{
		Log::get() << Log::level_error << "cannot write " << file_name << Log::endl;
		return false;
	}

	return true;
}

void NativeFileProvider::iterate(std::filesystem::path path, std::function<void(File::ptr)> f, bool recursive)
{
	if (recursive)
	{
		using namespace std::filesystem;
		std::error_code ec;
		recursive_directory_iterator dir(path, ec), end;

		if (!ec)
			while (dir != end)
			{
				if (!is_directory(*dir))
					f(get_file(dir->path().wstring()));

				++dir;
			}
		else
			Log::get() << Log::level_debug << path.string() << ": " << ec.message() << Log::endl;
	}
	else
	{
		using namespace std::filesystem;
		std::error_code ec;
		directory_iterator dir(path, ec), end;

		if (!ec)
			while (dir != end)
			{
				if (!is_directory(*dir))
					f(get_file(dir->path().wstring()));

				++dir;
			}
		else
			Log::get() << Log::level_debug << path.string() << ": " << ec.message() << Log::endl;
	}
}

void NativeFileProvider::iterate_dirs(std::filesystem::path path, std::function<void(std::filesystem::path)> f, bool recursive)
{
	if (recursive)
	{
		using namespace std::filesystem;
		std::error_code ec;
		recursive_directory_iterator dir(path, ec), end;

		if (!ec)
			while (dir != end)
			{
				if (is_directory(*dir))
					f(dir->path());

				++dir;
			}
		else
			Log::get() << Log::level_debug << path.string() << ": " << ec.message() << Log::endl;
	}
	else
	{
		using namespace std::filesystem;
		std::error_code ec;
		directory_iterator dir(path, ec), end;

		if (!ec)
			while (dir != end)
			{
				if (is_directory(*dir))
					f(dir->path().wstring());

				++dir;
			}
		else
			Log::get() << Log::level_debug << path.string() << ": " << ec.message() << Log::endl;
	}
}
