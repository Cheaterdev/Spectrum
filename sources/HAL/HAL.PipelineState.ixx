export module HAL:PipelineState;

import Core;
import :Types;
import :Device;
import :RootSignature;
import :Shader;
import :API.PipelineState;

export namespace HAL
{
	struct PipelineStateDesc
	{
		std::string name;
		VertexShader::ptr vertex;
		PixelShader::ptr pixel;
		GeometryShader::ptr geometry;
		HullShader::ptr hull;
		DomainShader::ptr domain;

		MeshShader::ptr mesh;
		AmplificationShader::ptr amplification;

		HAL::PrimitiveTopologyType topology;

		BlendState blend;
		RasterizerState rasterizer;
		RenderTargetState rtv;
		PipelineStateDesc();

		bool is_memory();

		bool operator==(const PipelineStateDesc& r) const = default;

		auto  operator<=>(const  PipelineStateDesc& r)  const = default;
	private:
		SERIALIZE_DECL();
	};

	class PipelineStateBase;
	class StateObject;

	// What a reload made so far: newer shaders, and newer collections built from them, by the object they replace.
	class PipelineChanges
	{
		std::map<const void*, std::shared_ptr<void>> newer;

	public:
		void add(const void* old, std::shared_ptr<void> newer_object) { newer[old] = std::move(newer_object); }
		void clear() { newer.clear(); }
		bool empty() const { return newer.empty(); }
		bool contains(const void* old) const { return newer.contains(old); }

		// The newer one, or `shader` itself when it has not changed.
		template<class T>
		ShaderWithId<T> latest(const ShaderWithId<T>& shader) const
		{
			if (shader)
				if (auto it = newer.find(shader.operator->()); it != newer.end())
					return std::static_pointer_cast<T>(it->second);
			return shader;
		}

		std::shared_ptr<StateObject> latest(const std::shared_ptr<StateObject>& collection) const;
	};

	// A pipeline is always built whole, from shaders that belong together. When their sources change, PipelineReload
	// builds a second pipeline from the new shaders and this one takes over the result, or stays as it was.
	class PipelineStateBase : public trackable<API::TrackedPipeline>, public virtual events::prop_handler, public API::PipelineStateBase
	{
		friend class API::PipelineStateBase;
		friend class PipelineReload;

		mutable std::mutex tracked_mutex;

		// Some of its shaders have changed and it has not, because another one does not compile (or it was never built for
		// that reason).
		std::atomic<bool> outdated = false;

		using trackable<API::TrackedPipeline>::tracked_info;
	protected:

		std::string cache;

		void set_tracked(std::shared_ptr<API::TrackedPipeline> built)
		{
			std::lock_guard<std::mutex> g(tracked_mutex);
			tracked_info = std::move(built);
		}

		// From the description's shaders. False when the driver refuses them; a `replacement` that fails is not an error.
		virtual bool build(bool replacement) = 0;

		using ShaderVisitor = std::function<void(const void* shader, const ResourceFileDepender& files)>;
		virtual void visit_shaders(const ShaderVisitor& visit) const = 0;

		// The same pipeline with the changed shaders, null when it cannot be built.
		virtual std::shared_ptr<PipelineStateBase> build_newer(const PipelineChanges& changes) const = 0;

		template<class T>
		static void visit(const ShaderVisitor& visitor, const ShaderWithId<T>& shader)
		{
			if (shader)
				visitor(shader.operator->(), shader->get_file_depends());
		}

	public:
		virtual ~PipelineStateBase() {};

		std::string name;
		RootSignature::ptr root_signature;

		std::shared_ptr<API::TrackedPipeline> get_tracked() const
		{
			std::lock_guard<std::mutex> g(tracked_mutex);
			return tracked_info;
		}

		// False while it has no usable set of shaders: draws with it are skipped.
		bool is_built() const
		{
			return get_tracked()->is_built();
		}
	};

	class PipelineState : public PipelineStateBase, public TypedObject<PipelineState>
	{
		friend class PipelineStateCache;

		PipelineState(Device& device, PipelineStateDesc _desc, std::string cache);

	public:
		PipelineState() = default;
		using ptr = s_ptr<PipelineState>;
		const  PipelineStateDesc desc;

		static ptr create(Device& device, PipelineStateDesc& desc, std::string name);

	protected:
		bool build(bool replacement) override;
		void visit_shaders(const ShaderVisitor& visit) const override;
		std::shared_ptr<PipelineStateBase> build_newer(const PipelineChanges& changes) const override;
	};

	struct ComputePipelineStateDesc
	{
		ComputeShader::ptr shader;

		std::string name;
		bool operator==(const ComputePipelineStateDesc& r) const = default;
		std::strong_ordering  operator<=>(const  ComputePipelineStateDesc& r)  const = default;

	private:
		SERIALIZE_DECL();
	};

	class ComputePipelineState : public PipelineStateBase
	{
		bool build(bool replacement) override;
		void visit_shaders(const ShaderVisitor& visit) const override;
		std::shared_ptr<PipelineStateBase> build_newer(const PipelineChanges& changes) const override;

		friend class PipelineStateCache;
		explicit ComputePipelineState(Device& device, const ComputePipelineStateDesc& _desc, std::string cache);

	public:
		using ptr = s_ptr<ComputePipelineState>;
		const ComputePipelineStateDesc desc;

		static ptr create(Device& device, ComputePipelineStateDesc& desc, std::string name);
	};

	class PipelineStateCache
	{
		::cache<PipelineStateDesc, PipelineState::ptr> cache;
		::cache<ComputePipelineStateDesc, ComputePipelineState::ptr> compute_cache;

		std::mutex m;
		std::map<std::string, std::string> binary_cache;

		Device& device;

	public:
		PipelineStateCache(Device& device);
		virtual ~PipelineStateCache();

		PipelineState::ptr get_cache(PipelineStateDesc& desc, std::string name = "");
		ComputePipelineState::ptr get_cache(ComputePipelineStateDesc& desc, std::string name = "");
	};

	struct HitGroup
	{
		std::wstring name;
		RootSignature::ptr local_root;

		HAL::HitGroupType type;
		std::wstring any_hit_shader;
		std::wstring intersection_shader;
		std::wstring closest_hit_shader;
	};

	struct LibraryObject
	{
		LibraryShader::ptr library;
		std::map<std::wstring, std::wstring> exports;

		void export_shader(std::wstring name, std::wstring as = L"");
	};

	enum class StateObjectType:uint
	{
		Collection,
		Raytracing
	};
	struct StateObjectDesc
	{
		StateObjectType type = StateObjectType::Raytracing;

		RootSignature::ptr global_root;

		std::list<LibraryObject> libraries;
		std::list<HitGroup> hit_groups;

		std::list<std::shared_ptr<StateObject>> collections;

		uint max_trace_recursion_depth = 0;
		uint max_payload_size_in_bytes = 0;
		uint max_attribute_size_in_bytes = 0;
	};

	class StateObject :public PipelineStateBase, public  API::StateObject, public TypedObject<StateObject>
	{
		bool build(bool replacement) override;
		void visit_shaders(const ShaderVisitor& visit) const override;
		std::shared_ptr<PipelineStateBase> build_newer(const PipelineChanges& changes) const override;

		static HAL::ShaderIdentifier identify(void* data);

		// Set only while add() runs: build() then adds `added_collections` to `base`
		// (D3D12: AddToStateObject, which compiles only what is new) instead of building everything again. A
		// backend without that ignores them and builds `desc`, which already holds both.
		std::shared_ptr<StateObject> base;
		std::list<std::shared_ptr<StateObject>> added_collections;

		static StateObjectDesc extended(const StateObjectDesc& base, const std::list<std::shared_ptr<StateObject>>& added);
		StateObject(std::shared_ptr<StateObject> base, std::list<std::shared_ptr<StateObject>> added);
		explicit StateObject(const StateObjectDesc& desc);

		// Set by build() when it extended `base` in place, so the identifiers of what `base` exports are unchanged.
		bool identifiers_kept = false;

	public:

		const StateObjectDesc desc;
		using ptr = std::shared_ptr<StateObject>;

		// A reload has replaced the pipeline: every identifier has to be fetched again.
		events::event<> event_change;

		static ptr create(const StateObjectDesc& desc);

		virtual ~StateObject() = default;
		// Null while the object is not built.
		HAL::ShaderIdentifier get_shader_id(std::wstring_view name);

		// A state object that is `base` plus these collections. `base` stays valid and in use, and the shader
		// identifiers of everything already in it are the same in the result when keeps_identifiers(), so only the new
		// exports' identifiers need fetching. D3D12 needs a raytracing pipeline (not a collection) made on a device
		// with Tier 1.1; other cases build the whole object from the merged description.
		static ptr add(const ptr& base, const std::list<ptr>& collections);

		// False when add() built the whole object instead (Vulkan, or D3D12 without Tier 1.1): every identifier the
		// base handed out must be fetched again from this object.
		bool keeps_identifiers() const { return identifiers_kept; }
	};

	template<class T>
	class Wrapper
	{
		std::shared_ptr<T>& pso;
	public:
		Wrapper(std::shared_ptr<T>& pso) :pso(pso)
		{
		}
		SERIALIZE()
		{
			IF_LOAD()
			{
				HAL::PipelineStateDesc desc;
				ar& NVP(desc);
				Device* _dev = nullptr;
				if constexpr (requires { cereal::get_user_data<universal_context>(ar); })
					_dev = cereal::get_user_data<universal_context>(ar).template get_context<Device*>();
				pso = HAL::PipelineState::create(*_dev, desc, desc.name);
			}
			else
			{
			auto& desc = pso->desc;
			ar& NVP(desc);
			}
		}
	};

	template<class K, class T>
	class WrapperMap
	{
		std::map<K, T>& pso;
	public:
		WrapperMap(std::map<K, T>& pso) :pso(pso)
		{
		}
		SERIALIZE()
		{
			IF_LOAD()
			{
				Device* _dev = nullptr;
				if constexpr (requires { cereal::get_user_data<universal_context>(ar); })
					_dev = cereal::get_user_data<universal_context>(ar).template get_context<Device*>();

				uint size;
				ar& NVP(size);
				for (uint i = 0; i < size; i++)
				{
					HAL::PipelineStateDesc desc;

					ar& NVP(desc);
					K k;

					ar& NVP(k);

					pso[k] = HAL::PipelineState::create(*_dev, desc, desc.name);
				}
			}
			else
			{
			uint size = static_cast<uint>(pso.size());
			ar& NVP(size);
			for (auto& [k, v] : pso)
			{
				ar& NVP(v->desc);
				ar& NVP(k);
			}
			}
		}
	};

	template<class T>
	auto wrap(std::shared_ptr<T>& ptr)
	{
		return Wrapper<T>(ptr);
	}

	template<class K, class T>
	auto wrap(std::map<K, T>& ptr)
	{
		return WrapperMap<K, T>(ptr);
	}
}
