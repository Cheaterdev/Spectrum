export module HAL:Shader;

import :ShaderCompiler;
import Core;
import :Enums;
import :UsedSlots;
import :Utils;   // get_backend_name() for per-backend shader cache
export std::optional<SlotID> get_slot(std::string_view slot_name);   // HAL.ixx exports it too; every declaration must agree (Clang)
export
{

	// Compiled shaders can travel inside the asset that uses them (a material's pipelines): saving with
	// `enabled()` writes each shader's cache file next to its header, loading puts it back in the shader cache
	// before the shader is looked up, so a device with no compiler never needs the source. Off unless an
	// offline tool turns it on.
	struct ShaderEmbedding
	{
		static bool& enabled() { static bool v = false; return v; }

		static std::filesystem::path cache_file(const HAL::ShaderHeader& header)
		{
			return std::filesystem::path("cache") / get_backend_name() / (hasher::file_name(header) + ".bin");
		}

		static std::string read(const HAL::ShaderHeader& header)
		{
			std::ifstream file(cache_file(header), std::ios::binary);
			if (!file.is_open())
				return {};
			return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
		}

		static void restore(const HAL::ShaderHeader& header, const std::string& blob)
		{
			if (blob.empty())
				return;

			// Assets load on several threads and share shaders: the file must appear complete or not at all
			// (a reader that finds it half written fails), and one thread writes it. It appears by rename, so the
			// check before the lock is safe; only a writer takes the lock.
			const auto path = cache_file(header);
			if (std::filesystem::exists(path))
				return;

			static std::mutex mutex;
			std::lock_guard<std::mutex> lock(mutex);

			if (std::filesystem::exists(path))
				return;
			std::error_code ec;
			std::filesystem::create_directories(path.parent_path(), ec);

			auto partial = path;
			partial += ".partial";
			{
				std::ofstream file(partial, std::ios::binary);
				file.write(blob.data(), (std::streamsize)blob.size());
			}
			std::filesystem::rename(partial, path, ec);
		}
	};

	// A loaded shader is not looked up while its archive is read: that runs on every asset worker at once and most
	// of what a material saves (its lazy PSO variants) is never created. It is resolved on first access instead,
	// once for all copies of this handle, and the shader resource map still gives one object per header.
	template<class T>
	class ShaderWithId
	{
		struct Pending
		{
			HAL::ShaderHeader header;
			std::string compiled;
			std::once_flag once;
			std::shared_ptr<T> shader;   // written only inside `once`
		};

		std::shared_ptr<T> shader;
		std::shared_ptr<Pending> pending;

		T* get() const
		{
			if (shader || !pending)
				return shader.get();

			std::call_once(pending->once, [p = pending.get()]()
			{
				PROFILE(L"shader_resolve");
				ShaderEmbedding::restore(p->header, p->compiled);
				p->shader = T::get_resource(p->header);
				p->compiled = {};
			});
			return pending->shader.get();
		}

		const HAL::ShaderHeader& header() const
		{
			return shader ? shader->get_header() : pending->header;
		}
	public:
		using ShaderType = T;
		ShaderWithId() = default;
		ShaderWithId(const std::shared_ptr<T>& o) :shader(o)
		{

		}

		ShaderWithId(T* o) :shader(o)
		{

		}

		ShaderWithId(std::nullptr_t) :shader(nullptr)
		{

		}

		T* operator->() const
		{
			return get();
		}

		T& operator*() const
		{
			return *get();
		}

		operator bool() const
		{
			return shader || pending;
		}

		bool operator==(const ShaderWithId<T>& r) const
		{
			auto a = get();
			auto b = r.get();
			size_t my = a ? a->id : -5;
			size_t other = b ? b->id : -5;

			return my == other;
		}
		std::strong_ordering  operator<=>(const  ShaderWithId<T>& r)  const
		{
			auto a = get();
			auto b = r.get();
			size_t my = a ? a->id : -5;
			size_t other = b ? b->id : -5;

			return my <=> other;
		}
	private:
		SERIALIZE()
		{

			if constexpr (Archive::is_saving::value)
				{

		
						bool has_header = !!*this;
						ar& NVP(has_header);

						if (has_header)
						{
							// From the handle, so saving a variant that was never created does not resolve its shaders.
							const HAL::ShaderHeader& header = this->header();
							ar& NP("shader->get_header()", header);   // the name it was always saved under

							std::string compiled;
							if (ShaderEmbedding::enabled())
							{
								// An unresolved handle has not put its blob in the shader cache yet.
								if (!shader)
									get();
								compiled = ShaderEmbedding::read(header);
							}
							ar& NVP(compiled);
						}
				}
				else
				{
	
				
							bool has_header;
						ar& NVP(has_header);

						if (has_header)
						{
							PROFILE(L"shader_ser_load");
							HAL::ShaderHeader header;
							ar& NVP(header);

							std::string compiled;
							ar& NVP(compiled);

							auto p = std::make_shared<Pending>();
							p->header = std::move(header);
							p->compiled = std::move(compiled);
							shader = nullptr;
							pending = std::move(p);
						}
						else
						{
							shader = nullptr;
							pending = nullptr;
						}

				
				}
		}
	};
	namespace HAL
	{
		//class PipelineStateBase;


		template<class _shader_type>
		class Shader : public ResourceManager<_shader_type, ShaderHeader>
		{
			using Manager = ResourceManager<_shader_type, ShaderHeader>;

			friend Manager;
		protected:
			static const char* compile_code;
			static const char* compile_code_dxil;

			unsigned int hash;
			unsigned int blob_hash;

			//   DX11_ClassLinkage class_linkage;
			//   std::vector<ID3D11ClassInstance*>    class_instances;
			virtual void compile() {};


			void operator=(const Shader& r)
			{
				Manager::operator=(r);
				// reflection = r.reflection;
				blob = r.blob;
				hash = r.hash;
				slots_usage = r.slots_usage;
				on_change();
			}


			void own_id()
			{
				blob_hash = crc32(blob.blob);
				this->id = shader_ids[blob_hash];
			}
		public:
			// Per-backend shader cache: a SPIR-V (Vulkan) blob and a DXIL (D3D12)
			// blob hash to the same source but must never share a cache slot.
			// → cache/<backend>/<hash>.bin
			static std::string cache_subfolder() { return get_backend_name(); }

			static cache<unsigned int, size_t> shader_ids;
			// Not the size of shader_ids: two shaders created at once would both see the same one.
			inline static std::atomic<size_t> last_shader_id = 0;
					CompiledShader blob;
		
			UsedSlots slots_usage;
			events::event<> on_change;
			const unsigned int& get_hash() const
			{
				return hash;
			}

			size_t id;

			binary& get_blob()
			{
				return blob.blob;
			}

			const HAL::ShaderHeader& get_header() const
			{
				return Manager::header;
			}

			static std::shared_ptr<_shader_type> load_native(const HAL::ShaderHeader& header, ResourceFileDepender& depender);
		private:
			// Defined in HAL.Shader.cpp, for the fixed set of shader types like load_native().
			SERIALIZE_DECL();
		};

		template<class _shader_type>
		cache<unsigned int, size_t> Shader<_shader_type>::shader_ids([](unsigned int)
			{
				return ++Shader<_shader_type>::last_shader_id;
			});







		class PixelShader : public Shader<PixelShader>
		{
			friend class Shader<PixelShader>;
			void init();
		public:

			using ptr = ShaderWithId<PixelShader>;

			static const ptr null;
		};


		class GeometryShader : public Shader<GeometryShader>
		{
			friend class Shader<GeometryShader>;
			void init();

		public:

			using ptr = ShaderWithId<GeometryShader>;

			static const ptr null;
		protected:
			friend class Context;


		};



		class VertexShader : public Shader<VertexShader>
		{
			friend class Shader<VertexShader>;
			void init();

		public:

			using ptr = ShaderWithId<VertexShader>;

			static const ptr null;


		};



		class HullShader : public Shader<HullShader>
		{
			friend class Shader<HullShader>;
			void init();
		public:
			using ptr = ShaderWithId<HullShader>;
			static const ptr null;
		};




		class DomainShader : public Shader<DomainShader>
		{
			friend class Shader<DomainShader>;
			void init();
		public:

			using ptr = ShaderWithId<DomainShader>;

			static const ptr null;
		};

		class ComputeShader : public Shader<ComputeShader>
		{
			friend class Shader<ComputeShader>;
			void init();
		public:

			using ptr = ShaderWithId<ComputeShader>;

			static const ptr null;
		};


		class MeshShader : public Shader<MeshShader>
		{
			friend class Shader<MeshShader>;
			void init();
		public:

			using ptr = ShaderWithId<MeshShader>;

			static const ptr null;
		};

		class AmplificationShader : public Shader<AmplificationShader>
		{
			friend class Shader<AmplificationShader>;
			void init();
		public:

			using ptr = ShaderWithId<AmplificationShader>;

			static const ptr null;
		};


		class LibraryShader : public Shader<LibraryShader>
		{
			friend class Shader<LibraryShader>;

			void init();
		public:

			using ptr = ShaderWithId<LibraryShader>;

			static const ptr null;


		};

	}



}