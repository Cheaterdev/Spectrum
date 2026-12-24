export module HAL:Resource.Texture;

import :HeapAllocators;
import :Device;
import :API.Resource;

import :TiledMemoryManager;
import :ResourceStates;
import :Fence;
import :Resource;

import Core;

export{
	namespace HAL
	{


		class TextureResource: public Resource
		{
			void init();
		//	std::vector<std::byte> read();
		std::vector<std::byte> read(uint i);
		// Reads [first_subresource, first_subresource+count) into one buffer laid
		// out per Device::get_texture_range_layout (the same on every backend), so
		// the whole range can be compressed as a single blob (see SERIALIZE below).
		std::vector<std::byte> read_range(uint first_subresource, uint count);
		public:
			using ptr = std::shared_ptr<TextureResource>;
			TextureResource() = default; // NULL texture
			TextureResource(Device& device, const ResourceDesc& desc, HeapType heap_type, TextureLayout initial_layout = TextureLayout::UNDEFINED, vec4 clear_value = vec4(0, 0, 0, 0));
			TextureResource(Device& device, const ResourceDesc& desc, PlacementAddress handle, vec4 clear_value = vec4(0, 0, 0, 0));
			TextureResource(Device& device, const ResourceDesc& desc, ResourceHandle handle, bool own = false);
			TextureResource(Device& device, const API::NativeImportHandle& handle, TextureLayout initial_layout);
			virtual ~TextureResource() {}
		private:

			std::vector<GPUBinaryData<true>> load_subresources; // TODO: make shared temp
			SERIALIZE_DECL();
		};

	}


}

