module HAL:Adapter;
import :Utils;

import d3d12;
import dxgi;
import Core;

namespace HAL
{
	Adapter::Adapter(DXGI::Adapter native_adapter) : native_adapter(native_adapter)
	{
		native_adapter->GetDesc(&adapter_desc);
		Log::get() << "// Adapter: " << adapter_desc.Description << Log::endl;

		uint ai = 0;
		IDXGIOutput* output;

		while (native_adapter->EnumOutputs(ai, &output) != DXGIResult::NotFound)
		{
			DXGI_OUTPUT_DESC output_desc;
			output->GetDesc(&output_desc);
			++ai;

			Log::get() << "// Output: " << output_desc.DeviceName << Log::endl;

			output->Release();
		}
	}

	const DXGI_ADAPTER_DESC& Adapter::get_desc() const { return adapter_desc; }

	AdapterInfo Adapter::get_info() const
	{
		return { adapter_desc.Description, adapter_desc.VendorId, adapter_desc.DeviceId, adapter_desc.DedicatedVideoMemory };
	}

	Adapters::Adapters()
	{
		CreateDXGIFactory2(0, IID_PPV_ARGS(&native_factory));
	}

	DXGI::Factory Adapters::get_factory() { return native_factory; }
}
