export module HAL:Adapter;
import :Utils;
import :Types;   // AdapterInfo

import d3d12;
import dxgi;

import Core;

export namespace HAL
{

	struct AdapterDesc
	{

	};

	class Adapter
	{
	public://///////////
		DXGI::Adapter native_adapter;
		DXGI_ADAPTER_DESC adapter_desc;
		Adapter(DXGI::Adapter native_adapter);

	public:
		using ptr = std::shared_ptr<Adapter>;


		const DXGI_ADAPTER_DESC& get_desc() const;
		AdapterInfo get_info() const;
	private:

		friend class Adapters;

	};

	struct DeviceDesc
	{
		HAL::Adapter::ptr adapter;
	};

	struct DeviceProperties
	{
		std::string name;
		bool rtx                    = false;   // ray tracing pipelines
		bool ray_query              = false;   // acceleration structures + inline RayQuery
		bool mesh_shader            = false;
		bool tiled_3d               = false;   // Tiled Resources Tier 3
		bool tiled_depth            = false;   // tiled depth textures (VSM atlas)
		bool streamed_textures      = false;   // TextureStreaming: reserved textures filled tile by tile, DirectStorage tile reads
		bool full_bindless          = false;
		bool direct_gpu_upload_heap = false;
		bool dlss                   = false;   // NVIDIA DLSS Super Resolution
		bool dlss_rr                = false;   // NVIDIA DLSS Ray Reconstruction
		uint32_t min_storage_buffer_offset_alignment = 1;
	};

	class Adapters :public Singleton<Adapters>
	{
		DXGI::Factory native_factory;

		friend class Singleton<Adapters>;
		Adapters();
	public:

		DXGI::Factory get_factory();
		void enumerate(auto f)
		{
			IDXGIAdapter4* padapter;

			uint i = 0;
			while (native_factory->EnumAdapterByGpuPreference (i++, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&padapter)) != DXGIResult::NotFound)
			{
				DXGI::Adapter adapter;
				adapter.Attach(padapter);

				f(std::make_shared<Adapter>(adapter));
			}
		}
	};
}
