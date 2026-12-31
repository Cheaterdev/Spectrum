export module Test.FileSystem;

#define TEST_MODULE_ID FileSystem

export import Test.Framework;

import Core;

namespace
{
	struct FileSystemSetup
	{
		FileSystemSetup()
		{
			auto provider = std::make_shared<NativeFileProvider>();
			FileSystem::get().register_provider(provider);

			// Here rather than in the tests that use it: other threads read the provider list once tests run.
			FileSystem::get().register_provider(std::make_shared<MountedFolders>(std::vector<NamedFolder>{
				{ "shaders/test_mounted", std::filesystem::temp_directory_path() / "test_mounted_folder" },
				{ "shaders/test_mounted", std::filesystem::temp_directory_path() / "test_mounted_folder2" },
				{ "shaders/test_split", std::filesystem::temp_directory_path() / "test_mounted_folder3", "part_" },
				{ "shaders/test_rest", std::filesystem::temp_directory_path() / "test_mounted_folder3" } }));
		}
	};

	static FileSystemSetup setup;
}

export namespace Test
{
	TEST(Core.FileSystem, MountedFolders)
	{
		const auto folder = std::filesystem::temp_directory_path() / "test_mounted_folder";
		const auto folder2 = std::filesystem::temp_directory_path() / "test_mounted_folder2";

		// Two folders under one name: the first that has the file is used.
		FileSystem::get().save_data(folder / "both.txt", "first");
		FileSystem::get().save_data(folder2 / "both.txt", "second");
		FileSystem::get().save_data(folder2 / "only_second.txt", "second");
		ASSERT_EQ(FileSystem::get().get_file("shaders/test_mounted/both.txt")->load_all(), std::string("first"));
		ASSERT_EQ(FileSystem::get().get_file("shaders/test_mounted/only_second.txt")->load_all(), std::string("second"));
		std::filesystem::remove_all(folder2);

		// One folder under two names: each file has only one of them.
		const auto folder3 = std::filesystem::temp_directory_path() / "test_mounted_folder3";
		FileSystem::get().save_data(folder3 / "part_a.txt", "a");
		FileSystem::get().save_data(folder3 / "b.txt", "b");
		ASSERT_TRUE(FileSystem::get().get_file("shaders/test_split/part_a.txt") != nullptr);
		ASSERT_TRUE(FileSystem::get().get_file("shaders/test_rest/part_a.txt") == nullptr);
		ASSERT_TRUE(FileSystem::get().get_file("shaders/test_split/b.txt") == nullptr);
		ASSERT_TRUE(FileSystem::get().get_file("shaders/test_rest/b.txt") != nullptr);
		std::filesystem::remove_all(folder3);

		const MountedFolders folders({ { "split", "code/a", "part_" }, { "rest", "code/a" }, { "deep", "code/a/sub" }, { ".", "code/root" }, { "shaders/.", "code/root2" } });
		ASSERT_EQ(folders.name_of("code/a/part_x.hlsl"), std::string("split/part_x.hlsl"));
		ASSERT_EQ(folders.name_of("code/a/x.hlsl"), std::string("rest/x.hlsl"));
		ASSERT_EQ(folders.name_of("code/a/../a/sub/x.hlsl"), std::string("deep/x.hlsl"));
		ASSERT_EQ(folders.name_of("code/root/x.hlsl"), std::string("x.hlsl"));
		ASSERT_EQ(folders.name_of("code/root2/x.hlsl"), std::string("shaders/x.hlsl"));
		ASSERT_EQ(folders.name_of("code/b/x.hlsl"), std::string(""));

		FileSystem::get().save_data(folder / "sub" / "a.txt", "content");

		auto file = FileSystem::get().get_file("shaders/test_mounted/sub/a.txt");
		ASSERT_TRUE(file != nullptr);
		ASSERT_EQ(file->file_name.generic_string(), std::string("shaders/test_mounted/sub/a.txt"));
		ASSERT_EQ(file->load_all(), std::string("content"));

		// Cache files written before names were normalized hold spellings like this one.
		ASSERT_TRUE(FileSystem::get().get_file("shaders/test_mounted/other/../sub/a.txt") != nullptr);
		ASSERT_TRUE(FileSystem::get().get_file("shaders/test_mounted/../test_mounted_folder/sub/a.txt") == nullptr);
		ASSERT_TRUE(FileSystem::get().get_file("shaders/test_mounted_folder/sub/a.txt") == nullptr);
		ASSERT_TRUE(std::filesystem::equivalent(FileSystem::get().disk_path("shaders/test_mounted/sub/a.txt"), folder / "sub" / "a.txt"));

		ResourceFileDepender depender;
		depender.add_depend(file);
		ASSERT_FALSE(depender.need_update());
		const auto time = std::filesystem::last_write_time(folder / "sub" / "a.txt");
		std::filesystem::last_write_time(folder / "sub" / "a.txt", time + std::chrono::seconds(1));
		ASSERT_TRUE(depender.need_update());

		std::filesystem::remove_all(folder);
	}

	// File I/O operations tests
	TEST(Core.FileSystem, SaveAndLoadString)
	{
		std::filesystem::path test_file = std::filesystem::temp_directory_path() / "test_string.txt";

		std::string original = "Hello, FileSystem!";
		bool saved = FileSystem::get().save_data(test_file, original);
		ASSERT_TRUE(saved);

		auto file = FileSystem::get().get_file(test_file);
		ASSERT_TRUE(file != nullptr);

		std::string loaded = file->load_all();
		ASSERT_EQ(loaded, original);

		std::filesystem::remove(test_file);
	}

	TEST(Core.FileSystem, SaveAndLoadMultilineText)
	{
		std::filesystem::path test_file = std::filesystem::temp_directory_path() / "test_multiline.txt";

		std::string original = "Line 1\nLine 2\nLine 3\n";
		FileSystem::get().save_data(test_file, original);

		auto file = FileSystem::get().get_file(test_file);
		std::string loaded = file->load_all();

		ASSERT_EQ(loaded, original);

		std::filesystem::remove(test_file);
	}

	TEST(Core.FileSystem, SaveLargeFile)
	{
		std::filesystem::path test_file = std::filesystem::temp_directory_path() / "test_large.txt";

		std::string original;
		for (int i = 0; i < 10000; ++i)
		{
			original += "This is line " + std::to_string(i) + "\n";
		}

		FileSystem::get().save_data(test_file, original);

		auto file = FileSystem::get().get_file(test_file);
		std::string loaded = file->load_all();

		ASSERT_EQ(loaded.length(), original.length());

		std::filesystem::remove(test_file);
	}

	TEST(Core.FileSystem, FileExistence)
	{
		std::filesystem::path test_file = std::filesystem::temp_directory_path() / "test_exists.txt";

		FileSystem::get().save_data(test_file, "test data");
		ASSERT_TRUE(std::filesystem::exists(test_file));

		auto file = FileSystem::get().get_file(test_file);
		ASSERT_TRUE(file != nullptr);

		std::filesystem::remove(test_file);
		ASSERT_FALSE(std::filesystem::exists(test_file));
	}

	// Path handling and manipulation tests
	TEST(Core.FileSystem, PathExtension)
	{
		std::filesystem::path file_path = "document.txt";
		ASSERT_EQ(file_path.extension().string(), std::string(".txt"));
	}

	TEST(Core.FileSystem, PathFilename)
	{
		std::filesystem::path file_path = "/home/user/documents/file.txt";
		ASSERT_EQ(file_path.filename().string(), std::string("file.txt"));
	}

	TEST(Core.FileSystem, PathParent)
	{
		std::filesystem::path file_path = "/home/user/documents/file.txt";
		std::filesystem::path parent = file_path.parent_path();
		ASSERT_TRUE(parent.string().contains("documents"));
	}

	TEST(Core.FileSystem, PathCombine)
	{
		std::filesystem::path dir = std::filesystem::temp_directory_path();
		std::filesystem::path filename = "test.txt";
		std::filesystem::path full_path = dir / filename;

		ASSERT_TRUE(full_path.string().contains("test.txt"));
	}

	TEST(Core.FileSystem, PathAbsolute)
	{
		std::filesystem::path relative = "file.txt";
		std::filesystem::path absolute = std::filesystem::absolute(relative);

		ASSERT_TRUE(absolute.is_absolute());
	}

	TEST(Core.FileSystem, PathRelative)
	{
		std::filesystem::path base = std::filesystem::temp_directory_path();
		std::filesystem::path full = base / "test.txt";
		std::filesystem::path relative = std::filesystem::relative(full, base);

		ASSERT_EQ(relative.string(), std::string("test.txt"));
	}

	TEST(Core.FileSystem, PathComparison)
	{
		std::filesystem::path path1 = "/home/user/file.txt";
		std::filesystem::path path2 = "/home/user/file.txt";
		std::filesystem::path path3 = "/home/user/other.txt";

		ASSERT_EQ(path1, path2);
		ASSERT_NE(path1, path3);
	}

	// Directory operations tests
	TEST(Core.FileSystem, CreateDirectory)
	{
		std::filesystem::path test_dir = std::filesystem::temp_directory_path() / "test_dir_123";

		if (std::filesystem::exists(test_dir))
			std::filesystem::remove_all(test_dir);

		std::filesystem::create_directory(test_dir);
		ASSERT_TRUE(std::filesystem::exists(test_dir));
		ASSERT_TRUE(std::filesystem::is_directory(test_dir));

		std::filesystem::remove(test_dir);
	}

	TEST(Core.FileSystem, CreateNestedDirectories)
	{
		std::filesystem::path test_dir = std::filesystem::temp_directory_path() / "test_nested" / "sub" / "deep";

		if (std::filesystem::exists(std::filesystem::temp_directory_path() / "test_nested"))
			std::filesystem::remove_all(std::filesystem::temp_directory_path() / "test_nested");

		std::filesystem::create_directories(test_dir);
		ASSERT_TRUE(std::filesystem::exists(test_dir));

		std::filesystem::remove_all(std::filesystem::temp_directory_path() / "test_nested");
	}

	TEST(Core.FileSystem, ListDirectoryFiles)
	{
		std::filesystem::path test_dir = std::filesystem::temp_directory_path() / "test_list_dir";

		if (std::filesystem::exists(test_dir))
			std::filesystem::remove_all(test_dir);

		std::filesystem::create_directory(test_dir);

		FileSystem::get().save_data(test_dir / "file1.txt", "content1");
		FileSystem::get().save_data(test_dir / "file2.txt", "content2");
		FileSystem::get().save_data(test_dir / "file3.txt", "content3");

		std::atomic<int> file_count(0);
		FileSystem::get().iterate(test_dir, [&file_count](auto)
		{
			file_count.fetch_add(1, std::memory_order_relaxed);
		}, false);

		ASSERT_EQ(file_count.load(std::memory_order_relaxed), 3);

		std::filesystem::remove_all(test_dir);
	}

	TEST(Core.FileSystem, ListDirectories)
	{
		std::filesystem::path test_dir = std::filesystem::temp_directory_path() / "test_list_dirs";

		if (std::filesystem::exists(test_dir))
			std::filesystem::remove_all(test_dir);

		std::filesystem::create_directory(test_dir);
		std::filesystem::create_directory(test_dir / "subdir1");
		std::filesystem::create_directory(test_dir / "subdir2");
		std::filesystem::create_directory(test_dir / "subdir3");

		std::atomic<int> dir_count(0);
		FileSystem::get().iterate_dirs(test_dir, [&dir_count](auto)
		{
			dir_count.fetch_add(1, std::memory_order_relaxed);
		}, false);

		ASSERT_EQ(dir_count.load(std::memory_order_relaxed), 3);

		std::filesystem::remove_all(test_dir);
	}

	TEST(Core.FileSystem, RecursiveDirectoryIteration)
	{
		std::filesystem::path test_dir = std::filesystem::temp_directory_path() / "test_recursive";

		if (std::filesystem::exists(test_dir))
			std::filesystem::remove_all(test_dir);

		std::filesystem::create_directory(test_dir);
		std::filesystem::create_directory(test_dir / "level1");
		std::filesystem::create_directory(test_dir / "level1" / "level2");

		FileSystem::get().save_data(test_dir / "file1.txt", "content");
		FileSystem::get().save_data(test_dir / "level1" / "file2.txt", "content");
		FileSystem::get().save_data(test_dir / "level1" / "level2" / "file3.txt", "content");

		std::atomic<int> file_count(0);
		FileSystem::get().iterate(test_dir, [&file_count](auto)
		{
			file_count.fetch_add(1, std::memory_order_relaxed);
		}, true);

		ASSERT_EQ(file_count.load(std::memory_order_relaxed), 3);

		std::filesystem::remove_all(test_dir);
	}

	TEST(Core.FileSystem, DirectorySize)
	{
		std::filesystem::path test_dir = std::filesystem::temp_directory_path() / "test_size";

		if (std::filesystem::exists(test_dir))
			std::filesystem::remove_all(test_dir);

		std::filesystem::create_directory(test_dir);

		FileSystem::get().save_data(test_dir / "file1.txt", "12345");
		FileSystem::get().save_data(test_dir / "file2.txt", "67890");

		std::atomic<size_t> total_size(0);
		FileSystem::get().iterate(test_dir, [&total_size](auto file)
		{
			std::string content = file->load_all();
			total_size.fetch_add(content.length(), std::memory_order_relaxed);
		}, false);

		ASSERT_EQ(total_size.load(std::memory_order_relaxed), static_cast<size_t>(10));

		std::filesystem::remove_all(test_dir);
	}

	TEST(Core.FileSystem, DeleteFile)
	{
		std::filesystem::path test_file = std::filesystem::temp_directory_path() / "test_delete.txt";

		FileSystem::get().save_data(test_file, "temporary");
		ASSERT_TRUE(std::filesystem::exists(test_file));

		std::filesystem::remove(test_file);
		ASSERT_FALSE(std::filesystem::exists(test_file));
	}

	TEST(Core.FileSystem, RenameFile)
	{
		std::filesystem::path test_file = std::filesystem::temp_directory_path() / "test_old.txt";
		std::filesystem::path new_file = std::filesystem::temp_directory_path() / "test_new.txt";

		FileSystem::get().save_data(test_file, "content");
		ASSERT_TRUE(std::filesystem::exists(test_file));

		std::filesystem::rename(test_file, new_file);
		ASSERT_FALSE(std::filesystem::exists(test_file));
		ASSERT_TRUE(std::filesystem::exists(new_file));

		std::filesystem::remove(new_file);
	}

	TEST(Core.FileSystem, CopyFile)
	{
		std::filesystem::path original = std::filesystem::temp_directory_path() / "test_original.txt";
		std::filesystem::path copy = std::filesystem::temp_directory_path() / "test_copy.txt";

		std::string content = "original content";
		FileSystem::get().save_data(original, content);

		std::filesystem::copy_file(original, copy);
		ASSERT_TRUE(std::filesystem::exists(copy));

		auto copied_file = FileSystem::get().get_file(copy);
		ASSERT_EQ(copied_file->load_all(), content);

		std::filesystem::remove(original);
		std::filesystem::remove(copy);
	}

	TEST(Core.FileSystem, FileSize)
	{
		std::filesystem::path test_file = std::filesystem::temp_directory_path() / "test_file_size.txt";

		std::string content = "0123456789";
		FileSystem::get().save_data(test_file, content);

		size_t size = std::filesystem::file_size(test_file);
		ASSERT_EQ(size, static_cast<size_t>(10));

		std::filesystem::remove(test_file);
	}

	TEST(Core.FileSystem, StorageWithoutAPartition)
	{
		const auto path = std::filesystem::temp_directory_path() / "test_storage_partition.bin";
		{
			FileDataStorage storage = FileDataStorage::create(path);
			storage.start_save();
			storage.put("number", 42);
			storage.save();
		}

		FileDataStorage storage(path);
		int value = 7;
		ASSERT_FALSE(storage.get("missing", value));
		ASSERT_FALSE(storage.has("missing"));
		ASSERT_EQ(value, 7);
		ASSERT_TRUE(storage.get("number", value));
		ASSERT_EQ(value, 42);

		std::filesystem::remove(path);
	}

	TEST(Core.FileSystem, StorageOfADamagedFile)
	{
		const auto path = std::filesystem::temp_directory_path() / "test_storage_damaged.bin";

		for (std::string content : { "", "short", "long enough to hold an offset, but it points nowhere" })
		{
			FileSystem::get().save_data(path, content);

			bool thrown = false;
			try { FileDataStorage storage(path); }
			catch (const std::exception&) { thrown = true; }
			ASSERT_TRUE(thrown);
		}

		std::filesystem::remove(path);
	}

	TEST(Core.FileSystem, DependerSeesChangedFiles)
	{
		using namespace std::chrono_literals;
		const auto path = std::filesystem::temp_directory_path() / "test_depender.txt";
		FileSystem::get().save_data(path, "content");
		const auto time = std::filesystem::last_write_time(path);

		ResourceFileDepender depender;
		depender.add_depend(FileSystem::get().get_file(path));
		ASSERT_FALSE(depender.need_update());

		std::filesystem::last_write_time(path, time + 100ms);   // within the same second
		ASSERT_TRUE(depender.need_update());

		std::filesystem::last_write_time(path, time - 1s);      // a zip archive's rounding
		ASSERT_FALSE(depender.need_update());

		std::filesystem::last_write_time(path, time - 1h);      // an older version put back
		ASSERT_TRUE(depender.need_update());

		std::filesystem::remove(path);
		ASSERT_FALSE(depender.need_update());                   // a build without the sources
	}

	struct CachedHeader
	{
		std::string name;
		bool operator<(const CachedHeader& r) const { return name < r.name; }
	private:
		SERIALIZE() { ar& NVP(name); }
	};

	struct CachedResource : public ResourceManager<CachedResource, CachedHeader>
	{
		inline static int created = 0;
		std::string content;

		static std::string cache_subfolder() { return "test_core"; }

		static std::shared_ptr<CachedResource> load_native(const CachedHeader& header, ResourceFileDepender&)
		{
			created++;
			if (header.name == "throws")
				throw std::runtime_error("cannot create it");

			auto result = std::make_shared<CachedResource>();
			result->content = "made from " + header.name;
			return result;
		}

		static std::filesystem::path cache_file(const std::string& name)
		{
			CachedHeader header;
			header.name = name;
			return std::filesystem::path("cache") / "test_core" / (hasher::file_name(header) + ".bin");
		}

		static std::string load(const std::string& name)
		{
			reset_manager();   // forget what is loaded, so that it comes from the cache file
			CachedHeader header;
			header.name = name;
			return get_resource(header)->content;
		}
	private:
		SERIALIZE() { ar& NVP(content); }
	};

	TEST(Core.FileSystem, ResourceCache)
	{
		std::filesystem::remove_all(std::filesystem::path("cache") / "test_core");
		CachedResource::created = 0;

		ASSERT_EQ(CachedResource::load("a"), std::string("made from a"));
		ASSERT_EQ(CachedResource::load("a"), std::string("made from a"));
		ASSERT_EQ(CachedResource::created, 1);

		// The cache file of another resource under this one's name, as after a hash collision.
		CachedResource::load("b");
		std::filesystem::copy_file(CachedResource::cache_file("b"), CachedResource::cache_file("a"),
			std::filesystem::copy_options::overwrite_existing);
		ASSERT_EQ(CachedResource::load("a"), std::string("made from a"));
		ASSERT_EQ(CachedResource::created, 3);

		FileSystem::get().save_data(CachedResource::cache_file("a"), "damaged");
		ASSERT_EQ(CachedResource::load("a"), std::string("made from a"));
		ASSERT_EQ(CachedResource::created, 4);

		// The second request tries again instead of waiting for ever.
		for (int i = 0; i < 2; i++)
		{
			bool thrown = false;
			CachedHeader header;
			header.name = "throws";
			try { CachedResource::get_resource(header); }
			catch (const std::runtime_error&) { thrown = true; }
			ASSERT_TRUE(thrown);
		}
		ASSERT_EQ(CachedResource::created, 6);

		CachedResource::reset_manager();
		std::filesystem::remove_all(std::filesystem::path("cache") / "test_core");
	}
}
