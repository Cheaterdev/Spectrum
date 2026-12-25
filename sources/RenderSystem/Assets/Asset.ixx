export module Graphics:Asset;

import HAL;
import :Texture;
import Core;
import ppl;


export
{

enum class AssetType : int
{
	Unknown,
	Texture,
	Mesh,
	Material,
	Binary,
	TiledTexture,
	Font
};

// What an asset file is for. An asset class serializes the parts the target needs and records in the file
// what it wrote, so one loader reads either: the editor keeps everything (a material's graph and its
// shader sources), a device build drops the editing data and keeps what drawing needs (a material's
// parameters, textures and compiled pipelines). Set by the offline tool before saving; Editor otherwise.
enum class AssetTarget : int
{
	Editor,
	Device
};

struct AssetSerialization
{
	static AssetTarget& target() { static AssetTarget t = AssetTarget::Editor; return t; }
};


class Asset;
class AssetManagerHolder;
class AssetHolder;
class AssetManager;
class AssetStorage;

template<class T>
struct AssetHoldable
{
	T* asset = nullptr;

};

class AssetListener
{
		friend class AssetManagerHolder;
		friend class AssetManager;

	protected:
		virtual void on_add_asset(AssetStorage*) = 0;
		virtual void on_remove_asset(AssetStorage*) = 0;
};

class AssetManagerHolder
{
		std::set<AssetListener*> listeners;

	protected:
		void on_add_asset(AssetStorage* a);
		void on_remove_asset(AssetStorage* a);
	public:

		virtual void add_listener(AssetListener* l);

		void remove_listener(AssetListener* l);
};

class AssetHolder;
class AssetReferenceBase
{
		friend class AssetHolder;
		friend class Asset;
	protected:
		std::shared_ptr<Asset> base_asset;
		AssetHolder*  owner = nullptr;
		void init();
	void destroy();

	public:

	AssetReferenceBase() = default;
		AssetReferenceBase(AssetHolder*  owner):owner(owner)
		{
			
		}
		const  AssetHolder* get_owner() const;
Guid get_id();

		explicit operator bool() const { return static_cast<bool>(base_asset); }

		virtual ~AssetReferenceBase();
};


template<class T>
class AssetReference : public AssetReferenceBase
{

		friend class AssetHolder;
	public:
		AssetReference(AssetHolder* owner,std::shared_ptr<T> asset = nullptr):AssetReferenceBase(owner)
		{
			base_asset = asset;
			init();
		}

		AssetReference( AssetReference<T>&& other);
		virtual ~AssetReference();
		T* operator->();
		std::shared_ptr<T> operator*();
		/* bool is_same_internal(const void* _asset) const override
		 {
			 return &asset == _asset;
		 }
		*/

		void operator=(const AssetReference<T> &r)
		{
			destroy();
			base_asset = r.base_asset;
			init();
		}

		template<class U>   // not T: that would shadow the class's own parameter
		void operator=(std::shared_ptr<U> asset)
		{
			destroy();
			base_asset = asset;
			init();
		}


		/*void operator=(AssetReference<T>&& r)
		{
			base_asset = r.base_asset;
			asset = r.asset;
			init();
			
		}*/
		/*const bool operator!=(const AssetReference<T>& r)const
		{
			return base_asset != r.base_asset;
		}

		const bool operator==(const AssetReference<T>& r) const
		{
			return base_asset == r.base_asset;
		}*/


		/*     void operator=(AssetReference<T>&& r)
			 {
				 base_asset = r.base_asset;
				 asset = r.asset;
				 init();
			 }*/
	
		AssetReference() = default;

	private:
	
		SERIALIZE();

		// We could define load_and_construct internally:
 template <class Archive>
 static void load_and_construct( Archive & ar, cereal::construct<AssetReference<T>> & construct )
 {
	std::shared_ptr<AssetHolder> owner;
	 ar& NVP(owner);
	construct(owner.get());
 }
 
};

class AssetHolder : public shared_object<AssetHolder>
{

		friend class Asset;

		friend class AssetReferenceBase;
		std::mutex m;
		std::set<AssetReferenceBase*> assets;
			void register_reference(AssetReferenceBase* r);

		void unregister_reference(AssetReferenceBase* r);
	public:

		template<class T>
		AssetReference<T> register_asset(s_ptr<T> link)
		{
			return AssetReference<T>(this,link);
		}
		
//		virtual std::shared_ptr<Asset> get_asset_holder() = 0;
	protected:
		virtual void on_asset_change(std::shared_ptr<Asset> asset);
	public:
		std::set<Guid> get_reference_ids();
		std::vector<std::shared_ptr<Asset>> get_referenced_assets();

		SERIALIZE_DECL();
		virtual ~AssetHolder();

};
class AssetStorage;
class Asset : public shared_object<Asset>, public AssetHolder, public edit_object, public virtual events::prop_handler
{
		friend class AssetManager;
		friend class AssetStorage;
		friend class AssetHolder;
		friend class AssetReferenceBase;
	protected:
		std::wstring name;
		std::mutex m;
		std::set<AssetReferenceBase*> references;
		virtual void shutdown();
		AssetStorage* holder = nullptr;
		std::set<std::wstring> additional_files;

		void add_reference(AssetReferenceBase* ref);

		void erase_reference(AssetReferenceBase* ref);

		
		bool changing_state = false;

		// Monotonic revision counter. Bumped whenever the asset's contents change
		// (e.g. reload_resource). Lets consumers created after a change detect they
		// were generated against stale contents — change notifications only reach
		// consumers that exist at change time.
		uint32_t version = 0;

		// Set while loading by an asset whose file is in an older layout it can still read: the storage then flags it
		// changed once the load is done, so the next save rewrites it. (mark_changed() during the load does nothing:
		// the asset has no holder yet.)
		bool resave_after_load = false;

		void start_changing_contents();
		// notify = false leaves the change unannounced: for a rebuild that is not an edit (a deserialized asset
		// building its runtime state), which must not bump the version or wake the consumers.
		void end_changing_contents(bool notify = true);


public:
	using shared_object<Asset>::get_ptr;
		Asset();

		virtual void try_register();
		std::shared_ptr<AssetStorage>  register_new(std::wstring name = L"", Guid g = Guid());
		std::wstring get_name();

		void set_name(std::wstring name);
		Guid get_id();

		uint32_t get_version() const { return version; }

		//void set_id(Guid id);

		//  void set_name(std::string name);

		virtual void update_preview(HAL::Texture::ptr);
	

		using ptr = s_ptr<Asset>;
		using ref = AssetReference<Asset>;

		virtual AssetType get_type();


		virtual ~Asset();;

		virtual void mark_changed() override;
		virtual void mark_contents_changed();

		virtual bool is_changed() override;
		virtual void save() override;

		virtual void reload_resource();

		// Extra named entries in the asset's file, next to "header", "editor" and "asset". An entry an older
		// file lacks is simply absent (FileDataStorage::has), so adding one never breaks saved assets.
		// Called by AssetStorage right after the asset itself is written / read.
		virtual void save_partitions(FileDataStorage& storage) {}

		// Around AssetStorage::save(), which writes a temporary file and then puts it in the old one's place. before_save()
		// runs before anything is written. before_replace() runs once the new file is written, just before it replaces the
		// old one: a handle kept open on the old file makes that fail, so it is closed here. after_save() runs once the new
		// file is in place, to point at the data in it. The last two run with FileDataStorage::relocation_mutex() held.
		virtual void before_save() {}
		virtual void before_replace() {}
		virtual void after_save(FileDataStorage& storage) {}
		virtual void load_partitions(FileDataStorage& storage, universal_context* context) {}

		virtual void load(std::istream&& s);

		virtual void save(std::ostream&& s);

	private:
		SERIALIZE_DECL();
};
//BOOST_SERIALIZATION_ASSUME_ABSTRACT(Asset);


class FolderItem;


class AssetStorage : public shared_object<AssetStorage>, public edit_object
{
		friend class Asset;
		friend class AssetManager;


		struct Header
		{
				Guid id;
				std::wstring name;

				std::set<Guid> references;
				std::set<std::wstring> additional_files;
				AssetType type;

			private:
				SERIALIZE_DECL();

		};

		struct Editor
		{
				HAL::Texture::ptr preview;
			private:
				SERIALIZE_DECL();
		};



		lazy<Header> header;
		lazy<Editor> editor;
		Asset::ptr asset;


		std::shared_ptr<FileDataStorage> archive;

		std::mutex stream_mutex;
		std::shared_ptr<FileDataStorage> get_archive();

		FolderItem* folder = nullptr;

		std::filesystem::path file_path;
		std::mutex m;
		std::mutex archive_mutex;

		// The load in flight (guarded by m): a second request for the same asset waits on it instead of loading again.
		std::shared_ptr<concurrency::task<Asset::ptr>> loading;

	  //  std::shared_ptr<std::istream> stream;
	//File::ptr my_file;
		AssetStorage(File::ptr f);
		void set_folder(FolderItem* f);

		bool contents_changed = false;

		// Writes only the "editor" partition (the preview) into the asset file, leaving the rest as it is. Nothing to do
		// while the file does not exist yet: the asset's first save is still to come and takes the preview with it.
		void save_preview();

		static std::filesystem::path make_file_name(const std::wstring& name, Guid id);

		// Waits for a save in progress.
		bool is_on_disk();

		// The last answer of has_all_references() and the registry version it was given for.
		std::mutex references_mutex;
		uint64_t references_checked_at = 0;
		bool references_present = false;

		std::atomic<bool> load_failed = false;
	public:
		events::event<const HAL::Texture::ptr&> on_preview;
		using ptr = s_ptr<AssetStorage>;
		AssetStorage(Asset::ptr _asset);


		virtual ~AssetStorage();
		FolderItem* get_folder();
		static AssetStorage::ptr try_load(File::ptr f);

		 std::set<Guid> get_references();
		const HAL::Texture::ptr& get_preview();

		virtual void update_preview();

		std::wstring get_name();
		AssetType get_type();

		bool need_update_preview();

		void mark_contents_changed();

		bool is_loaded();

		// Whether everything this asset references exists, and everything that references in turn. Reads only headers,
		// so a load that could not succeed is not started. What is missing goes to the log.
		bool has_all_references();

		// It cannot be loaded: a reference is missing, or loading it was tried and failed.
		bool is_broken();

		Asset::ptr get_asset();
		std::future<Asset::ptr> load_asset();
		// The same load without a thread waiting on it: references are chained, so loading a big asset does not
		// park one pool thread per dependency (the pool only grows slowly, which starved it).
		concurrency::task<Asset::ptr> load_asset_task();

		void get_asset(std::function<void(Asset::ptr)>);
		void save() override;

};

class FolderItem : public ::Tree<FolderItem, my_unique_vector<std::shared_ptr<FolderItem>>>
{
	std::filesystem::path name;
		std::vector<AssetStorage::ptr> assets;
		std::mutex m;

	public:

		FolderItem(std::filesystem::path name);
		using ptr = s_ptr<FolderItem>;
		virtual std::wstring get_name() const override;

		void add_asset(AssetStorage::ptr a);
		void remove_asset(const AssetStorage::ptr& a);

		void iterate_assets(std::function<void(AssetStorage::ptr)> f);
		FolderItem::ptr get_folder(std::filesystem::path name);
};



class AssetManager : public singleton<AssetManager>, public edit_container, public AssetManagerHolder
{
		friend class singleton<AssetManager>;
		friend class AssetStorage;

		AssetManager();
		~AssetManager();
		std::map<Guid, AssetStorage::ptr> assets;
		std::atomic<uint64_t> assets_version = 1;   // bumped when an asset is added, which can complete a broken one
		std::mutex assets_mutex;   // an import registers its assets from several threads; never held while loading one
		std::mutex m;
		std::vector<std::function<void()>> funcs;
		FolderItem::ptr tree_folders;

			void add_func(std::function<void()> f);

		void add_preview(Asset::ptr a);
		single_thread_executor preview_executor;

		// A new asset is written to its file in the background as soon as it is added: until it is, it exists only in
		// memory (an imported mesh keeps every Quanta page in RAM and cannot stream them from the file). Its preview,
		// drawn later, is added to the file on its own (AssetStorage::save_preview).
		void save_new(AssetStorage::ptr storage);

		// Saves the assets this one references first, if they have no file yet: a file naming an asset that is not on
		// disk cannot be loaded in the next session.
		static void save_with_references(const AssetStorage::ptr& storage);

		std::mutex saves_mutex;
		std::condition_variable saves_done;
		size_t saves_running = 0;
		void run_save(std::function<void()> save);

		// Makes `storage` the asset of this id. One already there (it could not be loaded) gives up its file, so that
		// two files never claim the same id.
		void insert_asset(Guid id, const AssetStorage::ptr& storage);
	public:

		// Saves still running need the device and the assets: called before either goes away.
		void wait_for_saves();

		using singleton<AssetManager>::get;
		template <class T = Asset>
		s_ptr<T> get(Guid id)
		{
			auto storage = get_storage(id);
			auto asset = storage ? storage->get_asset() : nullptr;
			return asset ? asset->template get_ptr<T>() : nullptr;
		}
		template<class T>
		typename T::ptr find(std::function<bool(typename T::ptr&)> f)
		{
			for (auto & storage : get_assets())
			{
				if (storage.second->get_type() == T::TYPE)
				{
					auto asset = storage.second->get_asset()->get_ptr<T>();
					if (asset && f(asset))return asset;
				}
		
			}

			return nullptr;
		}

		template<class T>
		typename T::ptr find_by_name(std::wstring name)
		{
			for (auto& storage : get_assets())
			{
				if (storage.second->get_type() == T::TYPE)
				{
					auto asset = storage.second->get_asset()->get_ptr<T>();
					if (asset&&asset->get_name()== name)return asset;
				}

			}

			return nullptr;
		}


		typename AssetStorage::ptr find_storage_by_name(std::wstring name);


		template <class T = Asset>
		s_ptr<T> get(Guid id, std::function<T*()> create_func)
		{
			if (auto existing = get<T>(id))
				return existing;

			auto asset = create_func();
			asset->register_new(asset->name, id);
			asset->save();
			return asset->template get_ptr<T>();
		}

		AssetStorage::ptr get_storage(Guid id);
		void reload_resources();


		std::function<bool(std::string)> msg_box_func;

		std::map<Guid, AssetStorage::ptr> get_assets();

		template<class T>
		AssetStorage::ptr add_asset(s_ptr<T> asset, std::wstring name = L"", Guid id = Guid())
		{
			auto storage = (new AssetStorage(asset))->get_ptr();

			if (!id.isValid())
				id = xg::new_guid();

			if (name.empty())
				name = convert(to_string(id));

			storage->header->id = id;
			storage->header->name = name;
			storage->file_path.replace_filename(AssetStorage::make_file_name(name, id));
			insert_asset(id, storage);
			on_add_asset(storage.get());
			save_new(storage);
			return storage;

		}
		FolderItem::ptr get_folders();


		virtual bool prompt(edit_object* obj);

		void tact();
		virtual void save(edit_object* obj);

		virtual void add_listener(AssetListener* l);

		virtual void remove_listener(AssetListener* l);
};

} // end export: Clang rejects out-of-class member definitions inside `export { }`

//////////////////////////////////////////////////////////////////////////
/*  AssetReference(AssetReference<T>&& other) : AssetReferenceBase(std::forward<AssetReferenceBase>(other))
{
asset = other.asset;
}*/
template<class T>
inline AssetReference<T>::AssetReference(AssetReference<T>&& other):AssetReferenceBase(other.owner)
{
	base_asset = other.base_asset;


	other.destroy();
	init();
}
	template<class T>
	T* AssetReference<T>::operator->()
		{
			return base_asset->get_ptr<T>().get();
		}template<class T>
		std::shared_ptr<T> AssetReference<T>::operator*()
		{
			return base_asset->get_ptr<T>();
		}
template<class T>
inline AssetReference<T>::~AssetReference()
{
	//destroy();

}


/*
test case only

std::vector<unsigned char> ids(16);
ids[0] = 1;
Guid material_tester_id(ids);
MeshAsset::ptr asset_ptr = AssetManager::get().get<MeshAsset>(material_tester_id);

if (!asset_ptr)
{
MeshAsset* asset = (new MeshAsset(L"resources\\mitsuba\\mitsuba-sphere.obj"));
asset->register_new(L"material_tester", material_tester_id);
//  asset->save();
asset_ptr = asset->get_ptr<MeshAsset>();
}

material_tester.reset(new MeshAssetInstance(asset_ptr));


*/



export {

// Central registry of every EngineAsset's loader. EngineAssets are namespace-
// scope globals (e.g. EngineAssets::brdf), so each registers a `[this]{ get_asset(); }`
// on construction and preload_engine_assets() force-loads them all once at
// graphics init. Without this, an engine asset first used inside a render pass is
// deserialized lazily DURING that frame (get_asset blocks on an async load),
// created in COMMON, and consumed before its deferred frame-begin promote runs —
// so every list touching it re-issues COMMON->read and trips D3D12 #1334.
inline std::vector<std::function<void()>>& engine_asset_preloaders()
{
	static std::vector<std::function<void()>> v;
	return v;
}

template<class T>
class EngineAsset
{
	//static std::map<AssetStorage::ptr, std::function<Asset*()>> assets;
	std::weak_ptr<T> asset;
	std::function<T*()> creator;
	Guid id; std::wstring name;
	std::mutex m;
public:
	EngineAsset(std::wstring name, std::function<T*()> creator) :name(name),creator(creator)
	{
		std::lock_guard<std::mutex> g(m);
		auto data = hasher::hash(convert(name));

		std::array<unsigned char, 16> ids;
		for (size_t i = 0; i < data.size(); i++)
			ids[i] = data[i];

		for (size_t i = data.size(); i < 16; i++)
			ids[i] = 0;
		id = Guid(ids);

		engine_asset_preloaders().push_back([this] { get_asset(); });
	}


	typename T::ptr get_asset()
	{
		std::lock_guard<std::mutex> g(m);

		auto shared = asset.lock();

		if (shared) return shared;

		shared = AssetManager::get().template get<T>(id);

		if (!shared &&creator)
		{
			if (AssetManager::get().get_storage(id))
				Log::get() << Log::level_warning << "engine asset " << convert(name) << " could not be loaded, creating it again from its source" << Log::endl;

			auto asset_ptr = creator();
			asset_ptr->register_new(name, id);
			shared = asset_ptr->template get_ptr<T>();
		}
		asset = shared;
		return shared;
	}


};

// Force-load every registered engine asset. Call once at graphics init (after
// the device and AssetManager exist) so engine assets rest in their canonical
// read state before the first frame, instead of being deserialized lazily mid-
// render. Idempotent: get_asset() returns the cached asset on repeat calls.
inline void preload_engine_assets()
{
	for (auto& loader : engine_asset_preloaders())
		loader();
}

} // end export again for the out-of-class serialize() definition below



template<class T>
template<class Archive>
void AssetReference<T>::serialize(Archive& ar)
{
	// save data required to construct instance
	auto owner_ptr = owner?owner->get_ptr():nullptr;
	ar& NVP(owner_ptr);

	//SAVE_PARENT(AssetReferenceBase);
	IF_LOAD()
	{
		owner = owner_ptr.get();
		Guid guid;
		ar& NVP(guid);

		if (guid.isValid())
		{
			auto storage = AssetManager::get().get_storage(guid);

			if (!storage)
				throw std::runtime_error("cant load reference, no asset storage");
			if (!storage->is_loaded())
				Log::get() << "UNWANTED BEHAVIOUR FOR " << "->" << convert(storage->get_name()) << " " << guid<< Log::endl;

			auto asset = storage->get_asset();

			if (!asset)
				throw std::runtime_error("cant load reference");
			base_asset = asset;
			init();
		}
	}

	else
	{

		Guid guid = get_id();
		ar& NVP(guid);
	}

	//        ar &NVP(data);
}

export {   // reopened (empty) so the original closing brace below still pairs
}