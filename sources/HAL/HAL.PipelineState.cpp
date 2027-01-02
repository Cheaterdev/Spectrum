module HAL:PipelineState;
import Core;
import :Device;
import :Shader;
import :PSO;
import :PipelineReload;
import :Utils;   // get_backend_name() for per-backend PSO cache

SERIALIZE_IMPL(HAL::PipelineStateDesc)
{
	ar& NVP(name);

	// Unused: saved materials have the number of a root layout here, from when there were several.
	int layout = 0;
	ar& NVP(layout);

	ar& NVP(topology);
	ar& NVP(blend);
	ar& NVP(rasterizer);
	ar& NVP(rtv);

	ar& NVP(pixel);
	ar& NVP(vertex);
	ar& NVP(geometry);
	ar& NVP(hull);
	ar& NVP(domain);

	ar& NVP(mesh);
	ar& NVP(amplification);
}

SERIALIZE_IMPL(HAL::ComputePipelineStateDesc)
{
	ar& NVP(name);
	ar& NVP(shader);
}

namespace HAL
{
	PipelineState::ptr PipelineState::create(Device& device, PipelineStateDesc& desc, std::string name)
	{
		return device.get_pipeline_state_cache().get_cache(desc, name);
	}

	ComputePipelineState::ptr ComputePipelineState::create(Device& device, ComputePipelineStateDesc& desc, std::string name)
	{
		return device.get_pipeline_state_cache().get_cache(desc, name);
	}

	PipelineState::PipelineState(Device& device, PipelineStateDesc _desc, std::string cache) : desc(_desc)
	{
		this->cache = cache;
		name = desc.name;
		root_signature = device.get_root_signature();
	}

	void PipelineState::visit_shaders(const ShaderVisitor& visitor) const
	{
		visit(visitor, desc.vertex);
		visit(visitor, desc.pixel);
		visit(visitor, desc.geometry);
		visit(visitor, desc.hull);
		visit(visitor, desc.domain);
		visit(visitor, desc.mesh);
		visit(visitor, desc.amplification);
	}

	std::shared_ptr<PipelineStateBase> PipelineState::build_newer(const PipelineChanges& changes) const
	{
		PipelineStateDesc changed = desc;
		changed.vertex = changes.latest(desc.vertex);
		changed.pixel = changes.latest(desc.pixel);
		changed.geometry = changes.latest(desc.geometry);
		changed.hull = changes.latest(desc.hull);
		changed.domain = changes.latest(desc.domain);
		changed.mesh = changes.latest(desc.mesh);
		changed.amplification = changes.latest(desc.amplification);

		ptr newer(new PipelineState(root_signature->get_device(), changed, ""));
		return newer->build(true) ? newer : nullptr;
	}

	PipelineStateCache::~PipelineStateCache()
	{
		std::lock_guard<std::mutex> g(m);

		FileDataStorage storage = FileDataStorage::create(std::filesystem::path("cache") / get_backend_name() / "pso.bin");
		storage.start_save();
		storage.put("cache", binary_cache);
		storage.save();
	}

	// What a driver blob is stored under: the name plus the hashes of the shader bytecode. The name alone is not enough:
	// the key variants of one PSO set share it, and a material pipeline's name ends in an id that is handed out per
	// run, so by name a blob was usually another pipeline's, which the driver rejects (an internal _com_error) before
	// the pipeline is compiled from scratch. A wrong match here still only costs that fallback.
	template<class... Shaders>
	static std::string blob_key(const std::string& name, const Shaders&... shaders)
	{
		if (name.empty())
			return {};

		std::string key = name;
		auto add = [&](const auto& shader)
		{
			key += '#';
			if (shader)
				key += std::to_string(shader->get_hash());
		};
		(add(shaders), ...);
		return key;
	}

	static std::string blob_key(const PipelineStateDesc& desc)
	{
		std::string key = blob_key(desc.name, desc.vertex, desc.pixel, desc.geometry, desc.hull, desc.domain, desc.mesh, desc.amplification);
		if (!key.empty())
			key += '#' + std::to_string(static_cast<int>(desc.topology));
		return key;
	}

	PipelineStateCache::PipelineStateCache(Device& device) :device(device), cache([this](const PipelineStateDesc& desc)
		{
			const std::string key = blob_key(desc);
			std::string binary;
			{
				std::lock_guard<std::mutex> g(m);
				binary = key.empty() ? "" : binary_cache[key];
			}

			PipelineState::ptr state;
			{
				PROFILE(L"pso_create_graphics");
				state = PipelineState::ptr(new PipelineState(this->device, desc, binary));
				this->device.get_pipeline_reload().create(state);
			}

			if (!key.empty())
			{
				std::lock_guard<std::mutex> g(m);
				binary_cache[key] = state->get_cache();
			}

			return state;
		}), compute_cache([this](const ComputePipelineStateDesc& desc)
			{
				const std::string key = blob_key(desc.name, desc.shader);
				std::string binary;
				{
					std::lock_guard<std::mutex> g(m);
					binary = key.empty() ? "" : binary_cache[key];
				}

				ComputePipelineState::ptr state;
				{
					PROFILE(L"pso_create_compute");
					state = ComputePipelineState::ptr(new ComputePipelineState(this->device, desc, binary));
					this->device.get_pipeline_reload().create(state);
				}

				if (!key.empty())
				{
					std::lock_guard<std::mutex> g(m);
					binary_cache[key] = state->get_cache();
				}

				return state;
			})
	{
		std::lock_guard<std::mutex> g(m);

		try
		{
			FileDataStorage storage(std::filesystem::path("cache") / get_backend_name() / "pso.bin");
			storage.get("cache", binary_cache);
		}
		catch (const std::exception& e)
		{
			// Only driver blobs: without them every pipeline is compiled again, and the file is replaced on exit.
			Log::get() << Log::level_warning << "The pipeline cache is damaged: " << e.what() << Log::endl;
			binary_cache.clear();
		}

		// Entries from before blob_key(): stored by name alone, never looked up again.
		std::erase_if(binary_cache, [](const auto& entry) { return entry.first.find('#') == std::string::npos; });
	}

	// A loaded description's shaders resolve on first access, and comparing them does that: resolve before the cache
	// lookup, or the shader loads run inside the cache's lock.
	static void resolve(const auto& shader)
	{
		if (shader)
			(void)shader.operator->();
	}

	PipelineState::ptr PipelineStateCache::get_cache(PipelineStateDesc& desc, std::string name)
	{
		desc.name = name;
		resolve(desc.vertex);
		resolve(desc.pixel);
		resolve(desc.geometry);
		resolve(desc.domain);
		resolve(desc.hull);
		resolve(desc.mesh);
		resolve(desc.amplification);
		return cache[desc];
	}

	ComputePipelineState::ptr PipelineStateCache::get_cache(ComputePipelineStateDesc& desc, std::string name)
	{
		desc.name = name;
		resolve(desc.shader);
		return compute_cache[desc];
	}

	PipelineStateDesc::PipelineStateDesc()
	{
		rtv.rtv_formats.emplace_back(Format::R8G8B8A8_UNORM);
		rasterizer.cull_mode = CullMode::Back;
		rasterizer.fill_mode = FillMode::Solid;
		topology = HAL::PrimitiveTopologyType::TRIANGLE;
	}

	bool PipelineStateDesc::is_memory()
	{
		if (vertex && vertex->get_header().file_name.empty()) return true;
		if (pixel && pixel->get_header().file_name.empty()) return true;
		if (geometry && geometry->get_header().file_name.empty()) return true;
		if (hull && hull->get_header().file_name.empty()) return true;
		if (domain && domain->get_header().file_name.empty()) return true;
		if (mesh && mesh->get_header().file_name.empty()) return true;
		if (amplification && amplification->get_header().file_name.empty()) return true;
		return false;
	}

	ComputePipelineState::ComputePipelineState(Device& device, const ComputePipelineStateDesc& _desc, std::string cache) : desc(_desc)
	{
		this->cache = cache;
		name = desc.name;
		root_signature = device.get_root_signature();
	}

	void ComputePipelineState::visit_shaders(const ShaderVisitor& visitor) const
	{
		visit(visitor, desc.shader);
	}

	std::shared_ptr<PipelineStateBase> ComputePipelineState::build_newer(const PipelineChanges& changes) const
	{
		ComputePipelineStateDesc changed = desc;
		changed.shader = changes.latest(desc.shader);

		ptr newer(new ComputePipelineState(root_signature->get_device(), changed, ""));
		return newer->build(true) ? newer : nullptr;
	}

	void LibraryObject::export_shader(std::wstring name, std::wstring as)
	{
		exports[name] = as;
	}

	HAL::ShaderIdentifier StateObject::identify(void* data)
	{
		HAL::ShaderIdentifier result;
		std::memcpy(result.data(), data, result.size());
		return result;
	}

	StateObjectDesc StateObject::extended(const StateObjectDesc& base, const std::list<std::shared_ptr<StateObject>>& added)
	{
		StateObjectDesc result = base;
		result.collections.insert(result.collections.end(), added.begin(), added.end());
		return result;
	}

	StateObject::StateObject(std::shared_ptr<StateObject> parent, std::list<std::shared_ptr<StateObject>> added)
		// Members are initialized in declaration order: base and added_collections, then desc from them.
		: base(std::move(parent)), added_collections(std::move(added)), desc(extended(base->desc, added_collections))
	{
		name = base->name;
	}

	StateObject::ptr StateObject::add(const ptr& base, const std::list<ptr>& collections)
	{
		ptr result(new StateObject(base, collections));
		result->desc.global_root->get_device().get_pipeline_reload().create(result);

		// A later rebuild (a shader changed) builds everything from `desc`.
		result->base.reset();
		result->added_collections.clear();
		return result;
	}

	StateObject::StateObject(const StateObjectDesc& _desc) : desc(_desc)
	{
		name = desc.type == StateObjectType::Collection ? "raytracing collection" : "raytracing pipeline";
	}

	StateObject::ptr StateObject::create(const StateObjectDesc& desc)
	{
		ptr result(new StateObject(desc));
		desc.global_root->get_device().get_pipeline_reload().create(result);
		return result;
	}

	void StateObject::visit_shaders(const ShaderVisitor& visitor) const
	{
		for (auto& l : desc.libraries)
			visit(visitor, l.library);
		for (auto& c : desc.collections)
			c->visit_shaders(visitor);
	}

	std::shared_ptr<PipelineStateBase> StateObject::build_newer(const PipelineChanges& changes) const
	{
		StateObjectDesc changed = desc;
		for (auto& l : changed.libraries)
			l.library = changes.latest(l.library);
		for (auto& c : changed.collections)
			c = changes.latest(c);

		ptr newer(new StateObject(changed));
		return newer->build(true) ? newer : nullptr;
	}

	std::shared_ptr<StateObject> PipelineChanges::latest(const std::shared_ptr<StateObject>& collection) const
	{
		auto it = newer.find(collection.get());
		return it == newer.end() ? collection : std::static_pointer_cast<StateObject>(it->second);
	}
}
