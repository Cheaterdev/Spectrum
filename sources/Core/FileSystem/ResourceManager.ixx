export module Core:ResourceManager;

import :Serializer;
import :Serialization;
import :Utils;
import :Log;
import :Singleton;

import stl.core;
import :FileSystem;
import :FileDepender;
import :FileDataStorage;

export
{
	class resource_system
	{
	};

	template<class _resource, class _header, class _concrete>
	class resource_manager_base : public Singleton<resource_manager_base<_resource, _header, _concrete>>
	{
		typedef ClassLogger<resource_system> Logger;
		friend _concrete;

		std::map<_header, std::shared_future<std::shared_ptr<_resource>>> resources;
		std::mutex m;

		template<class ...Args>
		std::shared_ptr<_resource> get_resource(const _header& h, Args... args)
		{
			std::shared_future<std::shared_ptr<_resource>> resource;
			std::promise<std::shared_ptr<_resource>> p;
			bool create = false;
			{
				std::lock_guard<std::mutex> g(m);
				auto& entry = resources[h];
				if (!entry.valid())
				{
					entry = p.get_future().share();
					create = true;
				}
				resource = entry;
			}

			if (create)
			{
				Logger::get() << Log::LEVEL_DEBUG << " creating new resource " << typeid(_resource).name() << " with header " << NP(typeid(_header).name(), h) << Log::endl;

				try
				{
					p.set_value(_concrete::create_new(h, args...));
				}
				catch (...)
				{
					// Whoever waits for it gets the exception; the next request tries again.
					{
						std::lock_guard<std::mutex> g(m);
						resources.erase(h);
					}
					p.set_exception(std::current_exception());
				}
				Logger::get() << Log::LEVEL_DEBUG << typeid(_resource).name() << " created" << Log::endl;
			}

			return resource.get();
		}

		void reload_all()
		{
			// On a copy: waiting for a resource that is still being created, or reloading one, can request others.
			std::vector<std::shared_future<std::shared_ptr<_resource>>> all;
			{
				std::lock_guard<std::mutex> g(m);
				for (auto& r : resources)
					all.push_back(r.second);
			}

			for (auto& r : all)
				if (auto resource = r.get())
					resource->reload_resource();
		}
	};

	template<class T>
	concept CanReload = requires(T t, T t2)
	{
		t = t2;
	};

	// Resources may opt into a cache subfolder via a static cache_subfolder().
	// Used to segregate backend-specific caches (shaders, textures → cache/<backend>/);
	// resources without one cache in the root.
	template<class T>
	concept HasCacheSubfolder = requires { T::cache_subfolder(); };

	template<class _resource, class _header>
	class resource_manager
	{
		typedef ClassLogger<resource_system> Logger;

		resource_file_depender file_depends;
		friend class resource_manager_base<_resource, _header, resource_manager<_resource, _header>>;
	public:
		virtual ~resource_manager()
		{
		}

		static std::shared_ptr<_resource> get_resource(const _header& h)
		{
			return resource_manager_base<_resource, _header, resource_manager<_resource, _header>>::get().get_resource(h);
		}

		static void reload_all()
		{
			resource_manager_base<_resource, _header, resource_manager<_resource, _header>>::get().reload_all();
		}

		void reload_resource()
		{
			if (!file_depends.need_update())
				return;

			file_depends.clear();
			std::shared_ptr<_resource> result = _resource::load_native(header, file_depends);

			if (result)
			{
				load_succeeded(result, header, file_depends);

				if constexpr (CanReload<_resource>)
					*((_resource*)this) = *result;

				Logger::get() << Log::LEVEL_DEBUG << "reload is good with header " << NP(typeid(_header).name(), header) << Log::endl;
			}
			else
				Logger::get() << Log::LEVEL_DEBUG << "reload is invalid" << Log::endl;
		}

		static void reset_manager()
		{
			resource_manager_base<_resource, _header, resource_manager<_resource, _header>>::reset();
		}

	protected:
		SERIALIZE()
		{
			ar& NVP(header);
			ar& NVP(file_depends);
		}

		_header header;

		// Cache directory for this resource type: "cache", optionally with a
		// per-resource subfolder (e.g. backend name for shaders/PSOs).
		static std::filesystem::path cache_directory()
		{
			std::filesystem::path dir("cache");
			if constexpr (HasCacheSubfolder<_resource>)
				dir /= _resource::cache_subfolder();
			return dir;
		}

		static std::filesystem::path cache_path(const _header& header)
		{
			return cache_directory() / (Hasher::file_name(header) + ".bin");
		}

		static std::shared_ptr<_resource> create_new(const _header& header)
		{
			if (auto result = load_from_cache(header))
				return result;

			return load_from_native(header);
		}

		// Null when there is no usable cache file: none, one made from sources that have changed since, one of another
		// header, or a damaged one.
		static std::shared_ptr<_resource> load_from_cache(const _header& header)
		{
			const std::filesystem::path path = cache_path(header);
			if (!FileSystem::get().get_file(path))
				return nullptr;

			try
			{
				FileDataStorage storage(path);

				_header h;
				resource_file_depender file_depends;
				if (!storage.get("header", h) || !storage.get("file_depends", file_depends) || !storage.has("resource"))
					return nullptr;

				// Compared as they are stored: a header may have members that are not serialized.
				if (Serializer::serialize(h) != Serializer::serialize(header) || file_depends.need_update())
					return nullptr;

				std::shared_ptr<_resource> result(new _resource());
				storage.get("resource", *result);
				result->file_depends = file_depends;
				result->header = header;

				// Name the underlying GPU resource after its cache source, so any
				// later D3D12 validation message identifies the actual file instead
				// of the generic "TextureResource::deserializing". Only compiles for
				// resource types that expose a HAL resource + a path-like header name
				// (textures); skipped for the rest.
				if constexpr (requires { result->resource->set_name(h.name.string()); })
					if (result->resource)
						result->resource->set_name("cache:" + h.name.string());

				return result;
			}
			catch (const std::exception& e)
			{
				Logger::get() << Log::LEVEL_WARNING << "damaged cache file " << path.string() << ": " << e.what() << Log::endl;
				return nullptr;
			}
		}

		static std::shared_ptr<_resource> load_from_native(const _header& header)
		{
			std::shared_ptr<_resource> result;
			resource_file_depender file_depends;
			result = _resource::load_native(header, file_depends);

			if (result)
				load_succeeded(result, header, file_depends);
			else
				Logger::get() << Log::LEVEL_ERROR << "Can't load " << typeid(_resource).name() << " with header " << NP(typeid(_header).name(), header) << Log::endl;

			return result;
		}

		static void load_succeeded(std::shared_ptr<_resource> result, const _header& header, const resource_file_depender& file_depends)
		{
			result->file_depends = file_depends;
			result->header = header;

			FileDataStorage storage = FileDataStorage::create(cache_path(header));
			storage.start_save();
			storage.put("header", header);
			storage.put("file_depends", file_depends);
			storage.put("resource", *result);

			storage.save();
		}
	};

	template<class _resource, class _header, class _context>
	class loader
	{
	protected:
		typedef std::function<std::shared_ptr<_resource>(const _header&, resource_file_depender&, _context&)> loader_func;
	private:
		// inline + in-class: an out-of-line definition here can't be instantiated by other modules under Clang
		inline static std::vector<loader_func> loaders;
		inline static std::once_flag inited;   // the first load calls _resource::init_default_loaders() (_resource is still incomplete here)
	public:
		static std::shared_ptr<_resource> get_resource(const _header& header, _context& context)
		{
			resource_file_depender depends;

			return load_native(header, depends, context);
		}

		static std::shared_ptr<_resource> load_native(const _header& header, resource_file_depender& used_files, _context& context)
		{
			std::call_once(inited, [] { _resource::init_default_loaders(); });

			std::shared_ptr<_resource> result;

			for (auto& l : loaders)
			{
				result = l(header, used_files, context);

				if (result)
					return result;
			}

			return result;
		}

		static void add_loader(loader_func l)
		{
			loaders.push_back(l);
		}
	};
}
