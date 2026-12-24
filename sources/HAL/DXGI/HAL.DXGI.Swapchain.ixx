export module HAL:API.SwapChain;
import wrl;
import Core;
import d3d12;
import dxgi;
import :Types;

export
{

	namespace HAL
	{

	
		
		namespace API
		{
			class SwapChain
			{
				
			protected:
				ComPtr<IDXGISwapChain3> m_swapChain;
				DXGI_SWAP_CHAIN_DESC desc;
				HANDLE swapchain_waiter;

				using native_container = ComPtr<IDXGISwapChain3>;
			public:
				
				virtual ~SwapChain() = default;
			};
		}

		
	}
}