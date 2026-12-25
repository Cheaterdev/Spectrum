module Graphics:Asset;
import RenderSystem;
import Core;
import ppl;
import windows;

import :AssetRenderer;
using namespace concurrency;

SERIALIZE_IMPL(AssetHolder) {}

SERIALIZE_IMPL(Asset)
{
	SAVE_PARENT(AssetHolder);
	cereal::wide_serialize(ar, name);
	cereal::wide_serialize(ar, additional_files);
	ar& NVP(version);
}

SERIALIZE_IMPL(AssetStorage::Header)
{
	ar& NVP(id);
	cereal::wide_serialize(ar, name);
	ar& NVP(references);
	cereal::wide_serialize(ar, additional_files);
	ar& NVP(type);
}

SERIALIZE_IMPL(AssetStorage::Editor)
{
	ar& NVP(preview);
}

REGISTER_TYPE(Asset);
CEREAL_FORCE_REGISTER(Asset);

CEREAL_FORCE_DYNAMIC_INIT(TextureAsset);
CEREAL_FORCE_DYNAMIC_INIT(MeshAsset);
CEREAL_FORCE_DYNAMIC_INIT(MaterialAsset);
CEREAL_FORCE_DYNAMIC_INIT(BinaryAsset);
CEREAL_FORCE_DYNAMIC_INIT(FontAsset);

AssetManager::AssetManager()
{
	//has_worker = false;

	tree_folders.reset(new FolderItem(std::wstring(L"All assets")));
	std::function<void(std::filesystem::path, FolderItem::ptr)> iter;
	iter = [this, &iter](std::filesystem::path name, FolderItem::ptr  w)
	{
		auto new_path = name / std::wstring(L"");
		auto  folder_name = name.filename();
		FolderItem::ptr f_item(new FolderItem(folder_name));
		w->add_child(f_item);
		FileSystem::get().iterate(name, [this, f_item](File::ptr f)
			{
				// Left by a save that was cut short. A complete one would claim the id of the asset it was replacing.
				if (to_path(f->file_name).extension() == L".tmp")
				{
					std::error_code ec;
					std::filesystem::remove(f->file_name, ec);
					return;
				}

				AssetStorage::ptr asset = AssetStorage::try_load(f);

				if (asset)
				{
					asset->set_folder(f_item.get());
					assets[asset->header->id] = asset;
					f_item->add_asset(asset);
					edit_container::add(asset.get());
				}
			}, false);
		FileSystem::get().iterate_dirs(new_path, std::bind(iter, std::placeholders::_1, f_item), false);
	};
	{
		auto t = CounterManager::get().start_count<FolderItem>();
		iter(std::wstring(L"assets"), tree_folders);
	}
	msg_box_func = [](const std::string& str)
	{
		return ask_yes_no(str.c_str(), "message");
	};
}

namespace
{
	// Previews are drawn on the render thread, from tact(). A preview is a render of a Scene, and every
	// scene draws from the same global node/mesh/material GPU buffers, which PreScene uploads into the
	// command list of whoever calls it first. Drawn from another thread while the main frame uploads, a
	// preview reads data that has not reached the GPU and comes out black.
	//
	// A job returns false when what it draws is not ready yet (a pipeline still compiling) and is tried
	// again on a later frame.
	std::mutex preview_jobs_mutex;
	std::deque<std::function<bool()>> preview_jobs;

	constexpr int preview_max_attempts = 1200;   // frames; a material that never compiles is given up on
	constexpr auto preview_frame_budget = std::chrono::milliseconds(8);
}

AssetManager::~AssetManager()
{
	preview_executor.stop_and_wait();
	//  std::lock_guard<std::mutex> g(m);
	tree_folders = nullptr;

	// Previews never drawn hold their assets, which must not outlive the device.
	{
		std::lock_guard<std::mutex> g(preview_jobs_mutex);
		preview_jobs.clear();
	}
	/*  while (assets.size())
	  {
		  Log::get() << "delete " << assets.begin()->second->get_name() << Log::endl;
		  assets.erase(assets.begin());
	  }
	*/
	funcs.clear();
}

void AssetManager::add_func(std::function<void()> f)
{
	std::lock_guard<std::mutex> g(m);
	funcs.emplace_back(f);
}

void AssetManager::add_preview(Asset::ptr asset)
{
	auto attempts = std::make_shared<int>(0);

	// Drawn into a texture of its own and handed over only when finished: the one the UI shows is never
	// drawn into.
	auto target = std::make_shared<HAL::Texture::ptr>();

	auto job = [this, asset, attempts, target]() -> bool
	{
		try
		{
			if (!*target)
				target->reset(new HAL::Texture(RenderSystem::get().get_device(), HAL::ResourceDesc::tex2d(HAL::Format::R16G16B16A16_FLOAT, { 256, 256 }, 1, 0, HAL::ResFlags::ShaderResource | HAL::ResFlags::RenderTarget | HAL::ResFlags::UnorderedAccess)));

			AssetRenderer::take_deferred();
			asset->update_preview(*target);
			RenderSystem::get().get_device().get_queue(HAL::CommandListType::DIRECT)->signal_and_wait();

			if (AssetRenderer::take_deferred())
			{
				if (++*attempts < preview_max_attempts)
					return false;

				Log::get() << Log::level_warning << "Preview of " << convert(asset->get_name()) << " gave up: what it draws never became ready" << Log::endl;
				return true;
			}
		}
		catch (const std::exception& e)
		{
			Log::get() << Log::level_error << e.what() << Log::endl;
			return true;
		}

		// Published on the render thread, so resource state tracking is coherent. Written to the file off it: that
		// reads the texture back and does file IO.
		add_func([this, asset, finished = *target]() {
			asset->holder->editor->preview = finished;
			asset->holder->on_preview(asset->holder->get_preview());

			if (!Application::test_mode)
				run_save([storage = asset->holder->get_ptr()]() { storage->save_preview(); });
		});

		return true;
	};

	std::lock_guard<std::mutex> g(preview_jobs_mutex);
	preview_jobs.push_back(job);
}

AssetStorage::ptr AssetManager::get_storage(Guid id)
{
	std::lock_guard<std::mutex> g(assets_mutex);
	auto it = assets.find(id);
	return it != assets.end() ? it->second : nullptr;
}

void AssetManager::insert_asset(Guid id, const AssetStorage::ptr& storage)
{
	AssetStorage::ptr replaced;
	{
		std::lock_guard<std::mutex> g(assets_mutex);
		auto& slot = assets[id];
		replaced = slot;
		slot = storage;

		if (replaced)
			edit_container::remove(replaced.get());
		edit_container::add(storage.get());
	}
	assets_version++;

	if (!replaced)
		return;

	storage->file_path = replaced->file_path;
	if (replaced->folder)
		replaced->folder->remove_asset(replaced);
	on_remove_asset(replaced.get());
}

void AssetManager::run_save(std::function<void()> save)
{
	{
		std::lock_guard<std::mutex> g(saves_mutex);
		saves_running++;
	}

	// Shared, so it can be emptied while the task object still exists: it holds the asset, which must not outlive the
	// device that wait_for_saves() lets go.
	auto job = std::make_shared<std::function<void()>>(std::move(save));
	create_task([this, job]()
		{
			try
			{
				(*job)();
			}
			catch (const std::exception& e)
			{
				Log::get() << Log::level_error << "asset save failed: " << e.what() << Log::endl;
			}
			*job = nullptr;

			std::lock_guard<std::mutex> g(saves_mutex);
			saves_running--;
			saves_done.notify_all();
		});
}

void AssetManager::wait_for_saves()
{
	std::unique_lock<std::mutex> g(saves_mutex);
	saves_done.wait(g, [this]() { return saves_running == 0; });
}

void AssetManager::save_with_references(const AssetStorage::ptr& storage)
{
	for (auto& reference : storage->asset->get_referenced_assets())
	{
		if (!reference->holder)
			continue;

		auto needed = reference->holder->get_ptr();
		if (needed->is_on_disk())
			continue;

		save_with_references(needed);
		if (!needed->is_on_disk())
		{
			Log::get() << Log::level_error << "asset " << convert(storage->get_name()) << " not saved: it references " << convert(needed->get_name()) << ", which could not be saved" << Log::endl;
			storage->mark_changed();
			return;
		}
	}

	// Cleared first: a change made while the save runs (a preview, an edit) marks it changed again.
	storage->on_save();
	storage->save();
}

void AssetManager::reload_resources()
{
	for (auto&& a : get_assets())
		if (auto asset = a.second->get_asset())
			asset->reload_resource();
}


FolderItem::ptr AssetManager::get_folders()
{
	return tree_folders;
}

bool AssetManager::prompt(edit_object* obj)
{
	AssetStorage* asset = static_cast<AssetStorage*>(obj);
	return msg_box_func(convert(asset->get_name()));
}

void AssetManager::tact()
{
	// Previews, on this (the render) thread, for a few milliseconds a frame: a texture preview is cheap,
	// a mesh or a material takes the whole budget.
	{
		std::deque<std::function<bool()>> batch;
		{
			std::lock_guard<std::mutex> g(preview_jobs_mutex);
			batch.swap(preview_jobs);
		}

		if (!batch.empty())
		{
			// Uploads wait for this thread's flush: do it now rather than at the next frame.
			RenderSystem::get().get_device().flush_uploads();

			std::deque<std::function<bool()>> not_ready;
			const auto start = std::chrono::steady_clock::now();

			while (!batch.empty() && std::chrono::steady_clock::now() - start < preview_frame_budget)
			{
				auto job = std::move(batch.front());
				batch.pop_front();

				if (!job())
					not_ready.push_back(std::move(job));
			}

			// What did not fit comes back first, then what was not ready, ahead of new requests.
			batch.insert(batch.end(), std::make_move_iterator(not_ready.begin()), std::make_move_iterator(not_ready.end()));

			std::lock_guard<std::mutex> g(preview_jobs_mutex);
			preview_jobs.insert(preview_jobs.begin(), std::make_move_iterator(batch.begin()), std::make_move_iterator(batch.end()));
		}
	}

	std::vector<std::function<void()>> copy;
	{
		std::lock_guard<std::mutex> g(m);
		copy = funcs;
		funcs.clear();
	}

	for (auto f : copy)
		f();
}

void AssetManager::save(edit_object* obj)
{
	// std::lock_guard<std::mutex> g(m);
	//  funcs.push_back([obj]()
	//  {
	AssetStorage* asset = static_cast<AssetStorage*>(obj);
	run_save([storage = asset->get_ptr()]()
		{
			// Only a loaded asset can have changed; an asset that is not loaded has nothing to write.
			if (storage->is_loaded())
				save_with_references(storage);
		});
	//  FileSystem::get().save_data("assets\\" + asset->name + ".asset", serializer::serialize(asset->get_ptr()));
	//  });
}

void AssetManager::save_new(AssetStorage::ptr storage)
{
	// Tests and spectrum_tool save what they need themselves: a late background save would change a mesh a test is
	// checking under it, or write into an assets folder the tool has already copied and removed.
	if (Application::test_mode)
		return;

	// The task holds the storage: the asset may be removed before it runs.
	run_save([storage]()
		{
			// Not if the save of an asset that references this one has already written it.
			if (storage->is_changed())
				save_with_references(storage);
		});
}

void AssetManager::add_listener(AssetListener* l)
{
	AssetManagerHolder::add_listener(l);

	for (auto a : assets)
		l->on_add_asset(a.second.get());
}

void AssetManager::remove_listener(AssetListener* l)
{
	for (auto a : assets)
		l->on_remove_asset(a.second.get());

	AssetManagerHolder::remove_listener(l);
}


//////////////////////////////////////////////////////////////////////////
void Asset::save()
{
	if (holder)	holder->save();
}


void AssetReferenceBase::destroy()
{
	if (base_asset)
		base_asset->erase_reference(this);

	if (owner)
		owner->unregister_reference(this);
}

const AssetHolder* AssetReferenceBase::get_owner() const
{
	return owner;
}

void AssetReferenceBase::init()
{
	if (base_asset)
		base_asset->add_reference(this);

	if (owner)
		owner->register_reference(this);
}

AssetReferenceBase::~AssetReferenceBase()
{
	destroy();
}

void Asset::add_reference(AssetReferenceBase* ref)
{
	m.lock();
	//	ASSERT(ref->owner==this);
	references.insert(ref);
	m.unlock();
}

void Asset::erase_reference(AssetReferenceBase* ref)
{
	m.lock();
	references.erase(ref);
	m.unlock();
}

Asset::Asset()
{
}

void Asset::try_register()
{
	AssetManager::get().add_asset(ptr(this));
}

AssetStorage::ptr Asset::register_new(std::wstring name, Guid g)
{
	if (name.empty())
		name = this->name;

	return AssetManager::get().add_asset(ptr(this), name, g);
}

Asset::~Asset()
{
}

void Asset::update_preview(HAL::Texture::ptr)
{
}
void Asset::set_name(std::wstring name)
{
	this->name = name;
}
/*
void Asset::set_name(std::string name)
{
	holder->name = name;
	mark_changed();
}

void Asset::set_id(Guid id)
{
	if (!holder->id.is_good())
		holder->id = id;
}
*/
Guid Asset::get_id()
{
	return holder->header->id;
}

std::wstring Asset::get_name()
{
	return holder->header->name;
}

void Asset::mark_changed()
{
	if (holder)
		holder->mark_changed();
}

void  Asset::start_changing_contents()
{
	changing_state = true;
}
void  Asset::end_changing_contents(bool notify)
{
	changing_state = false;

	if (notify)
		mark_contents_changed();
}


void Asset::mark_contents_changed()
{
	if (!changing_state)
	{
		// Bump before notifying so consumers see the new revision in on_asset_change,
		// and so consumers created later can detect they're behind (get_version()).
		version++;

		if (holder)
			holder->mark_contents_changed();

		std::set<AssetReferenceBase*> copy = references;

		for (auto&& r : copy)
			r->owner->on_asset_change(get_ptr());
	}
}

/*
template<class T>
template<class Archive>
void AssetReference<T>::serialize(Archive &ar, const unsigned int)
{
	ar &NVP(boost::serialization::base_object<AssetReferenceBase>(*this));

	if (Archive::is_loading::value)
	{
		Guid id;
		ar &NVP(id);

		if (id.is_good())
			asset = std::static_pointer_cast<T>(AssetManager::get().get(id));
	}
	else
	{
		if (asset)
		{
			if (asset->is_changed())
			{
				AssetManager::get().save(asset.get());
			}

			ar &NVP(asset->get_id());
		}
		else
			ar &NVP(Guid());
	}

	//        ar &NVP(data);
}*/
/*
template<class T>
AssetReference<T>::AssetReference(const std::shared_ptr<T> &_asset) : asset(const_cast<std::shared_ptr<T> &>(_asset))
{

}
*/

bool  Asset::is_changed()
{
	if (holder)
		return holder->is_changed();

	return false;
}

AssetStorage::AssetStorage(File::ptr f)
{
	//my_file = f;

	//	stream = str;
	//	archive = arch;
	file_path = f->file_name;
	header.create_func = [this]()->Header
	{
		std::lock_guard<std::mutex> g(archive_mutex);
		auto archive = get_archive();

			universal_context load_ctx;
					if (RenderSystem::is_good())
						load_ctx.get_context<HAL::Device*>() = &RenderSystem::get().get_device();
	
		Header res = archive->get<Header>("header", &load_ctx);
		return res;
	};
	editor.create_func = [this]()->Editor
	{
		std::lock_guard<std::mutex> g(archive_mutex);
		auto archive = get_archive();
					universal_context load_ctx;
					if (RenderSystem::is_good())
						load_ctx.get_context<HAL::Device*>() = &RenderSystem::get().get_device();
	
		auto res = archive->get<Editor>("editor",&load_ctx);
	
		on_preview(res.preview);
		return res;
	};

	on_preview.default_state = [this](std::function<void(const HAL::Texture::ptr&)> f)
	{
		create_task([f, this]()
			{
				f(editor->preview);
			});
	};
}

void AssetStorage::set_folder(FolderItem* f)
{
	folder = f;
}

std::filesystem::path AssetStorage::make_file_name(const std::wstring& name, Guid id)
{
	// The name comes from an imported file and can hold anything; the id keeps the file name unique.
	std::wstring safe = name.substr(0, 64);
	for (auto& c : safe)
		if (c < 32 || c > 126 || std::wstring_view(L"<>:\"/\\|?*").contains(c))
			c = L'_';

	return to_path(safe + L"_" + convert(to_string(id)) + L".asset");
}

AssetStorage::AssetStorage(Asset::ptr _asset) : asset(_asset)
{
	asset->holder = this;
	header.set(Header());
	editor.set(Editor());

	if (!header->id.isValid())
		header->id = xg::new_guid();

	if (header->name.empty())
		header->name = convert(to_string(header->id));

	header->type = asset->get_type();
	std::wstring type = L"";

	if (header->type == AssetType::Material)
		type = L"Materials";

	if (header->type == AssetType::Mesh)
		type = L"Meshes";

	if (header->type == AssetType::Texture)
		type = L"Textures";

	if (header->type == AssetType::Binary)
		type = L"Binary";

	if (header->type == AssetType::TiledTexture)
		type = L"TiledTextures";

	if (header->type == AssetType::Font)
		type = L"Fonts";

	file_path = to_path(L"assets") / to_path(type) / make_file_name(header->name, header->id);
	folder = AssetManager::get().get_folders()->get_folder(file_path).get();
	folder->add_asset(ptr(this));
	update_preview();
	mark_changed();
	on_preview.default_state = [this](std::function<void(const HAL::Texture::ptr&)> f)
	{
		f(editor->preview);
	};
}

AssetStorage::~AssetStorage()
{
	if (asset)
		asset->shutdown();

	asset = nullptr;

}

FolderItem* AssetStorage::get_folder()
{
	return folder;
}

AssetStorage::ptr AssetStorage::try_load(File::ptr f)
{
	bool is_asset = false;
	try
	{
		FileDataStorage file(f->file_name);
		is_asset = file.has("header") && file.has("editor") && file.has("asset");
	}
	catch (const std::exception& e)
	{
		Log::get() << Log::level_error << "Cant read asset file: " << e.what() << Log::endl;
	}

	if (is_asset)
		return AssetStorage::ptr(new AssetStorage(f));

	//ZipArchive::Ptr archive = ZipArchive::Create(f->get_new_stream());

	//if (archive->GetEntry("header"))
	//	if (archive->GetEntry("editor"))
	//		if (archive->GetEntry("asset"))
	//		{
	//			archive = nullptr;

	//			return AssetStorage::ptr(new AssetStorage(f));
	//		}


	return nullptr;
}

const HAL::Texture::ptr& AssetStorage::get_preview()
{
	return editor->preview;
}

void AssetStorage::update_preview()
{
	if (Application::test_mode) return;
	AssetManager::get().add_preview(get_asset());

	//.add_func([this]() { get_asset()->update_preview(preview);});
	//	AssetManager::get(). get_asset()->update_preview(preview);
//	thread_pool::get().enqueue();
}
std::wstring AssetStorage::get_name()
{
	return header->name;
}
AssetType AssetStorage::get_type()
{
	return header->type;
}
bool AssetStorage::need_update_preview()
{
	return !editor->preview.get() || contents_changed;
}
void AssetStorage::mark_contents_changed()
{
	contents_changed = true;
	update_preview();
}
void  AssetStorage::get_asset(std::function<void(Asset::ptr)> f)
{
	if (asset)
	{
		f(asset);
		return;
	}

	load_asset_task().then([f](Asset::ptr loaded)
		{
			f(loaded);
		});
}

std::future<Asset::ptr> AssetStorage::load_asset()
{
	auto promise = std::make_shared<std::promise<Asset::ptr>>();
	auto result = promise->get_future();

	try
	{
		load_asset_task().then([promise](task<Asset::ptr> finished)
			{
				try
				{
					promise->set_value(finished.get());
				}
				catch (...)
				{
					promise->set_exception(std::current_exception());
				}
			});
	}
	catch (...)
	{
		promise->set_exception(std::current_exception());
	}
	return result;
}

task<Asset::ptr> AssetStorage::load_asset_task()
{
	// Whoever asks first loads; the others wait for that load. `loading` is checked before `asset`, so an asset that
	// is already set but still being finished (partitions, holder) is not handed out early.
	task_completion_event<Asset::ptr> done;
	{
		std::lock_guard<std::mutex> g(m);

		if (loading)
			return *loading;

		if (asset)
			return task_from_result(asset);

		// As a failed task, not a throw: a caller chaining dependencies would otherwise leave its own load half-started.
		if (!get_archive())
			return task_from_exception<Asset::ptr>(std::make_exception_ptr(std::exception()));

		if (!has_all_references())
			return task_from_result(Asset::ptr());

		loading = std::make_shared<task<Asset::ptr>>(done);
	}
	auto in_flight = *loading;

	auto finish = [this, done](Asset::ptr result)
	{
		{
			std::lock_guard<std::mutex> g(m);
			loading.reset();
		}
		done.set(result);
	};

	auto archive = get_archive();

	if (archive)
	{
		std::vector<task<bool>> tasks;

		for (auto r : header->references)
		{
				auto storage = AssetManager::get().get_storage(r);

			// has_all_references() found them all, and assets are never removed.
			ASSERT(storage);

			if(!storage->is_loaded())
			// Chained, not waited on: a thread blocked per dependency starves the pool, which only adds threads slowly.
			tasks.emplace_back(storage->load_asset_task().then([r, storage](task<Asset::ptr> finished)
				{
					try
					{
						std::stringstream s;
						s << "loading " << r;
						auto task = task_info_manager::get().create_task(convert(s.str()));


						if (!storage)
							return false;

						PROFILE(L"asset_load_reference");
						if (!finished.get())
							return false;
								Log::get() << "asset loaded " << storage->get_name()<<" " << r <<Log::endl;
					}

					catch (const std::exception& e)
					{
						Log::get() << "asset loading fail" << e.what() << Log::endl;
						return false;
					}

					return true;
				}));
		}

		when_all(begin(tasks), end(tasks)).then([this, finish, archive](const std::vector<bool>& dependencies)
			{
			// The dependencies are in. The work itself runs on the Asset lane, low priority: as many loads at once as that
			// lane has workers, and never the workers the frame needs.
			thread_pool::get().enqueue_detached(enqueue_options{ task_priority::Low, task_lane::Asset, L"asset_load" }, [this, finish, archive, results = dependencies]()
			{
				bool refresh_header = false;
				{
					std::lock_guard<std::mutex> g(archive_mutex);

					try
					{
						for (auto r : results)
							if (!r)
							{
								load_failed = true;
								finish(nullptr);
								return;
							}

						auto t = CounterManager::get().start_count<AssetStorage>(convert(header->name));


						universal_context load_ctx;
						if (RenderSystem::is_good())
							load_ctx.get_context<HAL::Device*>() = &RenderSystem::get().get_device();
						{
							PROFILE(L"asset_deserialize");
							asset = archive->get<Asset::ptr>("asset", &load_ctx);
						}
						{
							PROFILE(L"asset_load_partitions");
							asset->load_partitions(*archive, &load_ctx);
						}

						asset->holder = this;
						if (asset->resave_after_load)
							mark_changed();

						// Files saved before references were tracked, or edited since, carry a stale header.
						refresh_header = asset->get_reference_ids() != header->references;
						load_failed = false;
					}
					catch (const std::exception& e)
					{
						load_failed = true;
						Log::get() << "asset loading fail" << e.what() << Log::endl;
					}

					finish(asset);
				}

				// save() takes archive_mutex itself. Only when the header differs, so the next load is a no-op.
				if (refresh_header)
				{
					try
					{
						PROFILE(L"asset_refresh_header_save");
						save();
					}
					catch (const std::exception& e)
					{
						Log::get() << "asset header refresh fail" << e.what() << Log::endl;
					}
				}
			});
			});
		return in_flight;
	}

	finish(nullptr);
	throw std::exception();
}

bool AssetStorage::is_loaded()
{
	return !!asset;
}

bool AssetStorage::has_all_references()
{
	if (asset)
		return true;

	std::lock_guard<std::mutex> g(references_mutex);
	const uint64_t version = AssetManager::get().assets_version;
	if (references_checked_at == version)
		return references_present;

	PROFILE(L"asset_check_references");
	std::set<Guid> seen;
	std::vector<AssetStorage::ptr> to_visit;
	references_present = true;

	auto visit = [&](AssetStorage& owner)
	{
		// A loaded asset has everything it references in memory.
		if (owner.asset)
			return;

		for (auto& id : owner.header->references)
		{
			if (!seen.insert(id).second)
				continue;

			if (auto storage = AssetManager::get().get_storage(id))
			{
				to_visit.push_back(storage);
				continue;
			}

			references_present = false;
			Log::get() << Log::level_error << "asset " << convert(header->name) << " is broken: " << convert(owner.header->name) << " references " << id << ", which does not exist" << Log::endl;
		}
	};

	visit(*this);
	while (!to_visit.empty())
	{
		auto storage = to_visit.back();
		to_visit.pop_back();
		visit(*storage);
	}

	references_checked_at = version;
	return references_present;
}

bool AssetStorage::is_broken()
{
	return !asset && (load_failed || !has_all_references());
}

Asset::ptr AssetStorage::get_asset()
{
	if (asset)
		return asset;

	PROFILE(L"asset_get_asset_wait");
	return load_asset().get();
}

void AssetStorage::save()
{
	auto task = task_info_manager::get().create_task(std::wstring(L"saving") + file_path.generic_wstring());

	try
	{
		std::lock_guard<std::mutex> g(archive_mutex);
		header->references = asset->get_reference_ids();

		asset->before_save();

		FileDataStorage storage = FileDataStorage::create(file_path);

		// Written to a temporary file: the old one stays readable meanwhile (streamed pages are read from it, and the
		// save copies them out of it).
		storage.start_save();
		storage.put("header", *header.get());
		storage.put("editor", *editor.get());
		storage.put("asset", asset);
		asset->save_partitions(storage);

		{
			// From the rename until the asset points at the new layout, nothing may turn an old offset into a read.
			std::unique_lock<std::shared_mutex> moving(FileDataStorage::relocation_mutex());

			// DirectStorage keeps the asset files its streamed reads use open (which blocks the rename) and reopens them on
			// the next read: let go only now, under the lock, once its reads in flight are done.
			if (RenderSystem::is_good())
				RenderSystem::get().get_device().get_ds_queue().close_file(file_path);
			asset->before_replace();

			if (!storage.save())
				throw std::runtime_error("the file was not written");
			asset->after_save(storage);
		}

		std::lock_guard<std::mutex> s(stream_mutex);
		archive = nullptr;   // it holds the old file's partition table
		//auto archive = ZipArchive::Create();
		//
		//data_packer::create_entry(archive, "header", serializer::serialize(*header.get()));
		//data_packer::create_entry(archive, "editor", serializer::serialize(*editor.get()));
		//data_packer::create_entry(archive, "asset", serializer::serialize(asset));
		//FileSystem::get().save_data(file_path, data_packer::zip_to_string(archive));
	}

	catch (const std::exception& e)
	{
		Log::get() << Log::level_error << "Cant save asset" << asset->get_name() << ": " << e.what() << Log::endl;
		mark_changed();   // still to be saved
	}
}

bool AssetStorage::is_on_disk()
{
	std::lock_guard<std::mutex> g(archive_mutex);
	return std::filesystem::exists(file_path);
}

void AssetStorage::save_preview()
{
	// Behind a save in progress, whose file it then writes into.
	std::lock_guard<std::mutex> g(archive_mutex);
	if (!std::filesystem::exists(file_path))
		return;

	// The new file is built beside the old one (a copy of it with the preview added), with nothing held: that is the
	// slow part, and streamed reads of the old file go on meanwhile.
	FileDataStorage storage(file_path);
	bool written = storage.stage("editor", *editor.get());
	if (written)
	{
		// Nothing in the file moves, so no offset held elsewhere changes; but the file itself is replaced, and no read
		// of it may be under way while it is.
		std::unique_lock<std::shared_mutex> moving(FileDataStorage::relocation_mutex());

		// DirectStorage keeps the files it reads open, which stops this one being replaced. It lets go once its reads in
		// flight are done, and opens the file again on its next read.
		if (RenderSystem::is_good())
			RenderSystem::get().get_device().get_ds_queue().close_file(file_path);
		if (asset)
			asset->before_replace();

		written = storage.commit();
	}
	if (!written)
		mark_changed();   // the next save writes it with the rest

	std::lock_guard<std::mutex> s(stream_mutex);
	archive = nullptr;   // it holds the partition table from before
}

void AssetManagerHolder::on_add_asset(AssetStorage* a)
{
	for (auto l : listeners)
		l->on_add_asset(a);
}

void AssetManagerHolder::on_remove_asset(AssetStorage* a)
{
	for (auto l : listeners)
		l->on_remove_asset(a);
}

void AssetManagerHolder::add_listener(AssetListener* l)
{
	listeners.insert(l);
}

void AssetManagerHolder::remove_listener(AssetListener* l)
{
	listeners.erase(l);
}

void AssetHolder::register_reference(AssetReferenceBase* r)
{
	m.lock();
	assets.insert(r);
	m.unlock();
}

void AssetHolder::unregister_reference(AssetReferenceBase* r)
{
	m.lock();
	assets.erase(r);
	m.unlock();
}

void AssetHolder::on_asset_change(std::shared_ptr<Asset> asset)
{
}

std::set<Guid> AssetHolder::get_reference_ids()
{
	std::set<Guid> r;
	m.lock();

	// An empty reference (nothing assigned, or dropped before saving) has no id and names nothing.
	for (auto a : assets)
		if (a && a->get_id().isValid())
			r.insert(a->get_id());

	m.unlock();
	return r;
}

std::vector<std::shared_ptr<Asset>> AssetHolder::get_referenced_assets()
{
	std::lock_guard<std::mutex> g(m);
	std::vector<std::shared_ptr<Asset>> result;
	for (auto a : assets)
		if (a && a->base_asset)
			result.push_back(a->base_asset);
	return result;
}

std::shared_ptr<FileDataStorage> AssetStorage::get_archive()
{
	std::lock_guard<std::mutex> g(stream_mutex);
	if (!archive)
		archive = std::make_shared<FileDataStorage>(file_path);
	return archive;
}

std::set<Guid> AssetStorage::get_references()
{
	// The header's set is only refreshed by save(); a loaded asset knows its current references.
	if (asset)
		return asset->get_reference_ids();

	return header->references;
}

FolderItem::FolderItem(std::filesystem::path name)
{
	this->name = name;
}

AssetType Asset::get_type()
{
	return AssetType::Unknown;
}

void Asset::shutdown()
{
}

void Asset::reload_resource()
{
}

void Asset::load(std::istream&& s)
{
}

void Asset::save(std::ostream&& s)
{
}

AssetHolder::~AssetHolder()
{
	// Outstanding AssetReferenceBase instances can outlive this holder (e.g.
	// a shared_ptr held elsewhere after the owning node is removed).
	// destroy() null-checks owner before unregistering, but nothing nulled
	// it here -- leaving a dangling AssetHolder* that use-after-freed on
	// later destruction. Null it out now so that check actually holds.
	std::lock_guard<std::mutex> g(m);
	for (auto* r : assets)
		if (r)
			r->owner = nullptr;
}

AssetStorage::ptr AssetManager::find_storage_by_name(std::wstring name)
{
	for (auto& storage : get_assets())
	{
		if (storage.second->get_name() == name) return storage.second;
	}
	return nullptr;
}

std::map<Guid, AssetStorage::ptr> AssetManager::get_assets()
{
	std::lock_guard<std::mutex> g(assets_mutex);
	return assets;
}

Guid AssetReferenceBase::get_id()
{
	if (base_asset)
		return base_asset->get_id();
	return Guid();
}

std::wstring  FolderItem::get_name() const
{
	return name.generic_wstring();
}

void FolderItem::add_asset(AssetStorage::ptr a)
{
	m.lock();
	assets.push_back(a);
	m.unlock();
}

void FolderItem::remove_asset(const AssetStorage::ptr& a)
{
	std::lock_guard<std::mutex> g(m);
	std::erase(assets, a);
}

void FolderItem::iterate_assets(std::function<void(AssetStorage::ptr)> f)
{
	m.lock();

	for (auto&& a : assets)
		f(a);

	m.unlock();
}

FolderItem::ptr FolderItem::get_folder(std::filesystem::path name)
{
	std::lock_guard<std::mutex> g(m);
	//	name = name.substr(0, name.find_last_of(L"\\") + 1);
	//	int delim = name.find_first_of(L"\\");

	if (std::filesystem::is_regular_file(name))
		return get_ptr();

	auto folder_name = *name.begin();// name.substr(0, delim);
	if (folder_name == name)
		return get_ptr();
	auto other_name = std::filesystem::relative(name, folder_name);

	//if (folder_name.empty())
	//	return get_ptr();

	for (auto p : childs)
	{
		if (p->get_name() == folder_name)
			return p->get_folder(other_name);
	}

	//	std::wstring next_folder_name = other_name.substr(0, other_name.find_first_of(L"\\"));
	FolderItem::ptr p(new FolderItem(folder_name));
	add_child(p);
	return p->get_folder(other_name);
	//	tree_folders->
}
