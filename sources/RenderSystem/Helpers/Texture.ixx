export module Graphics:Texture;

import RenderSystem;
import Core;
import HAL;

export
{
	namespace HAL
	{


		struct TextureHeader
		{
			std::filesystem::path name;
			bool force_srgb;
			bool mips = true;
			TextureHeader() = default;
			virtual ~TextureHeader() = default;

			TextureHeader(std::filesystem::path name, bool force_srgb = false, bool mips = true);
			auto  operator<=>(const  TextureHeader& r)  const = default;
		private:
			SERIALIZE_DECL();
		};

		enum class PixelSpace : int {
			None,
			MakeLinear,
			MakeSRGB
		};


		class Texture : public ResourceManager<Texture, TextureHeader>
		{
			friend class ResourceManager<Texture, TextureHeader>;
		protected:
			Device* device = nullptr;

			Texture();

			Texture(void*);


			Format original_format;

			Texture2DView texture_2d_view;
			// Lazily built on first texture_2d_srgb() call -- most textures
			// (normal/roughness/metallic/...) never need this second view, so
			// building it eagerly for every texture would waste a descriptor-
			// heap slot per texture for a view that usually goes unused.
			Texture2DView texture_2d_view_srgb;
			Texture3DView texture_3d_view;
			CubeView cube_view;

			void init();
		public:
			// Per-backend: the serialized texel data is GDeflate-compressed on
			// D3D12 (DirectStorage) and raw on Vulkan, so the caches can't be shared.
			// → cache/<backend>/<hash>.bin
			static std::string cache_subfolder() { return get_backend_name(); }

			const ResourceDesc& get_desc() const;
			HAL::TextureResource::ptr resource;

			HAL::TextureResource::ptr feedback;
			using ptr = s_ptr<Texture>;

			ivec3 get_size(int mip = 0);
			Texture2DView& texture_2d();
			// Same underlying resource as texture_2d(), reinterpreted through
			// Format::to_srgb() so hardware sRGB-decodes on every Sample() --
			// for a color texture (albedo/specular tint/emissive) whose bytes
			// are gamma-encoded, as opposed to normal/roughness/metallic data
			// which must stay linear and should keep using texture_2d().
			Texture2DView& texture_2d_srgb();
			Texture3DView& texture_3d();
			CubeView& cube();

			static ptr load_native(const TextureHeader& header, ResourceFileDepender& depender);
			static ptr load_native(Device& device, const TextureHeader& header, ResourceFileDepender& depender);

			bool is_rt();


			static const ptr null;

			// clear_value: the optimized clear value baked into the resource. Must
			// match the colour actually passed to ClearRenderTargetView or D3D12
			// warns (#820) and takes a slower clear path.
			Texture(Device& device, HAL::ResourceDesc desc, TextureLayout initial_layout = TextureLayout::UNDEFINED, vec4 clear_value = vec4(0, 0, 0, 0));

			static Texture::ptr create(Device& device, HAL::TextureData::ptr& data);

			HAL::TextureData::ptr get_data() const;

			void upload_data(HAL::TextureData::ptr);
			Texture::ptr compress();

			SERIALIZE_DECL();
		};
	}


}
