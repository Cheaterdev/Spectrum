module HAL:SwapChain;
import :Device;
import :Queue;
import :DLSS;


import d3d12;
import dxgi;
import windows;

namespace HAL
{
	SwapChain::SwapChain(Device& device, SwapChainDesc c_desc) :device(device)
	{

		HWND hwnd = static_cast<HWND>(c_desc.window->get_native_window());
		RECT r;
		GetClientRect(hwnd, &r);
		logical_size = { std::max<int>(1, r.right - r.left), std::max<int>(1, r.bottom - r.top) };
		capacity = logical_size;
		oversized = c_desc.oversized;
		// Not monitor-sized: a big buffer costs ~4 ms/frame in the compositor (see resize()).
		if (c_desc.oversized)
		{
			capacity.x = (capacity.x + 255) & ~255;
			capacity.y = (capacity.y + 255) & ~255;
		}

		DXGI_SWAP_CHAIN_DESC1 native_desc = {};
		native_desc.Width = capacity.x;
		native_desc.Height = capacity.y;
		// NONE (flip model): the buffer is shown 1:1 from its top-left corner and cropped to
		// the window, so an oversized buffer needs no ResizeBuffers when the window changes.
		// Don't call SetSourceSize: with NONE it doesn't crop, DXGI scales the source region up to
		// the whole buffer and the picture is magnified by capacity/window; with STRETCH the
		// compositor ignored it.
		native_desc.Scaling = c_desc.oversized ? DXGI_SCALING_NONE : DXGI_SCALING_STRETCH;
		native_desc.Format = ::to_native(c_desc.format);
		native_desc.Stereo = c_desc.stereo && HAL::Adapters::get().get_factory()->IsWindowedStereoEnabled();
		native_desc.SampleDesc.Count = 1;
		native_desc.SampleDesc.Quality = 0;
		native_desc.BufferUsage = DXGI::USAGE_RENDER_TARGET_OUTPUT | DXGI::USAGE_BACK_BUFFER;
		native_desc.BufferCount = (c_desc.oversized ? 3 : 2) + static_cast<int>(native_desc.Stereo);
		native_desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;

		//native_desc.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
		{
			// Needed for Present(0, ALLOW_TEARING) to run uncapped in windowed mode.
			ComPtr<IDXGIFactory7> tear_factory;
			BOOL allow_tearing = false;
			if (succeeded(CreateDXGIFactory2(0, IID_PPV_ARGS(&tear_factory))) &&
				succeeded(tear_factory->CheckFeatureSupport(DXGI::FEATURE_PRESENT_ALLOW_TEARING, &allow_tearing, sizeof(allow_tearing))) && allow_tearing)
				native_desc.Flags |= DXGI::SWAP_CHAIN_FLAG_ALLOW_TEARING;
		}

		ComPtr<IDXGISwapChain1> swap_chain1;
		HRESULT res = HAL::Adapters::get().get_factory()->CreateSwapChainForHwnd(
			device.get_queue(CommandListType::DIRECT)->get_native().Get(),
			static_cast<HWND>(c_desc.window->get_native_window()),
			&native_desc, nullptr, nullptr, &swap_chain1);

		swap_chain1.As(&swap_chain);

		// Manual hooking's substitute for the interposer's automatic
		// IDXGISwapChain::Present hook — see [[project-streamline-dlss-integration]].
		if (Nvidia::Streamline::get().available())
		{
			IDXGISwapChain3* raw = swap_chain.Detach();
			void* raw_void = raw;
			if (Nvidia::Streamline::get().upgrade_interface(&raw_void))
				raw = static_cast<IDXGISwapChain3*>(raw_void);
			swap_chain.Attach(raw);
		}

		swap_chain->GetDesc(&desc);

		// FP16 backbuffers are scRGB: linear Rec.709, 1.0 = 80 nits, values
		// above 1 reach into HDR. DWM converts this for SDR displays too, so the
		// same buffer works whether or not the monitor is in HDR mode.
		if (native_desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT)
		{
			uint support = 0;
			if (succeeded(swap_chain->CheckColorSpaceSupport(DXGI::COLOR_SPACE_RGB_FULL_G10_NONE_P709, &support))
				&& (support & DXGI::SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT))
				swap_chain->SetColorSpace1(DXGI::COLOR_SPACE_RGB_FULL_G10_NONE_P709);
			else
				Log::get() << Log::level_warning << "[SwapChain] scRGB color space not supported for present" << Log::endl;
		}

		native_window = c_desc.window->get_native_window();
		refresh_display_info();

		frames.resize(desc.BufferCount);
		on_change();
		  
	//	swapchain_waiter = swap_chain->GetFrameLatencyWaitableObject();

		//DWORD result = WaitForSingleObjectEx(
		//	swapchain_waiter,
		//	1000, // 1 second timeout (shouldn't ever occur)
		//	true
		//);
	}

	void SwapChain::present()
	{
		//uint index = frame_index;

		auto native = swap_chain;
		const bool immediate = present_immediate;
		device.get_queue(CommandListType::DIRECT)->run([native, immediate](){
			PROFILE(L"Present");
			DXGI_SWAP_CHAIN_DESC1 sc_desc = {};
			native->GetDesc1(&sc_desc);
			const bool can_tear = (sc_desc.Flags & DXGI::SWAP_CHAIN_FLAG_ALLOW_TEARING) != 0;
			native->Present(immediate ? 0 : 1, immediate && can_tear ? DXGI::PRESENT_ALLOW_TEARING : 0);
			});
	
		frames[frame_index].fence_event = device.get_queue(CommandListType::DIRECT)->signal();

		frame_index = (frame_index + 1) % static_cast<uint>(frames.size());
	/*	DWORD result = WaitForSingleObjectEx(
			swapchain_waiter,
			1000, // 1 second timeout (shouldn't ever occur)
			true
		);		 */
	}

	void  SwapChain::on_change()
	{
		frame_index = swap_chain->GetCurrentBackBufferIndex();
		for (uint n = 0; n < frames.size(); n++)
		{
			D3D::Resource  render_target;
			swap_chain->GetBuffer(n, IID_PPV_ARGS(&render_target));
			frames[n].render_target.reset(new TextureResource(device, API::NativeImportHandle{render_target}, TextureLayout::PRESENT));
			frames[n].render_target->set_name(std::string("swap_chain_") + std::to_string(n));
			
		}

		frames[0].render_target->debug=true;

			frame_index = swap_chain->GetCurrentBackBufferIndex();
	}

	namespace
	{
		// Windows' per-display "SDR content brightness", via DisplayConfig
		// (DXGI does not expose it). Matches the DXGI output by GDI device name.
		float query_sdr_white_nits(const wchar_t* gdi_device_name)
		{
			uint path_count = 0, mode_count = 0;
			if (GetDisplayConfigBufferSizes(Windows::OnlyActiveDisplayPaths, &path_count, &mode_count) != WinError::None)
				return 80.0f;

			std::vector<DISPLAYCONFIG_PATH_INFO> paths(path_count);
			std::vector<DISPLAYCONFIG_MODE_INFO> modes(mode_count);
			if (QueryDisplayConfig(Windows::OnlyActiveDisplayPaths, &path_count, paths.data(), &mode_count, modes.data(), nullptr) != WinError::None)
				return 80.0f;

			for (uint i = 0; i < path_count; ++i)
			{
				DISPLAYCONFIG_SOURCE_DEVICE_NAME source = {};
				source.header.type      = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
				source.header.size      = sizeof(source);
				source.header.adapterId = paths[i].sourceInfo.adapterId;
				source.header.id        = paths[i].sourceInfo.id;
				if (DisplayConfigGetDeviceInfo(&source.header) != WinError::None)
					continue;
				if (wcscmp(source.viewGdiDeviceName, gdi_device_name) != 0)
					continue;

				DISPLAYCONFIG_SDR_WHITE_LEVEL white = {};
				white.header.type      = DISPLAYCONFIG_DEVICE_INFO_GET_SDR_WHITE_LEVEL;
				white.header.size      = sizeof(white);
				white.header.adapterId = paths[i].targetInfo.adapterId;
				white.header.id        = paths[i].targetInfo.id;
				if (DisplayConfigGetDeviceInfo(&white.header) != WinError::None)
					return 80.0f;

				// Documented encoding: 1000 == 80 nits.
				return white.SDRWhiteLevel / 1000.0f * 80.0f;
			}
			return 80.0f;
		}
	}

	void SwapChain::refresh_display_info()
	{
		PROFILE(L"refresh_display_info");

		// A fresh factory every time: an existing one keeps reporting the
		// output state from when it was created (IsCurrent() goes false but
		// GetDesc1 stays stale), so HDR being toggled in Windows would be missed.
		ComPtr<IDXGIFactory7> factory;
		if (failed(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory))))
			return;

		RECT wr;
		if (!GetWindowRect(static_cast<HWND>(native_window), &wr))
			return;

		ComPtr<IDXGIOutput6> best;
		long best_area = -1;

		ComPtr<IDXGIAdapter1> adapter;
		for (uint a = 0; succeeded(factory->EnumAdapters1(a, &adapter)); ++a)
		{
			ComPtr<IDXGIOutput> output;
			for (uint o = 0; succeeded(adapter->EnumOutputs(o, &output)); ++o)
			{
				DXGI_OUTPUT_DESC od;
				output->GetDesc(&od);
				const RECT& r = od.DesktopCoordinates;
				long w = std::max(0L, std::min(wr.right, r.right) - std::max(wr.left, r.left));
				long h = std::max(0L, std::min(wr.bottom, r.bottom) - std::max(wr.top, r.top));
				if (w * h > best_area)
				{
					ComPtr<IDXGIOutput6> o6;
					if (succeeded(output.As(&o6)))
					{
						best_area = w * h;
						best = o6;
					}
				}
			}
		}

		DisplayInfo info;
		if (best)
		{
			DXGI_OUTPUT_DESC1 d;
			if (succeeded(best->GetDesc1(&d)))
			{
				info.hdr                 = d.ColorSpace == DXGI::COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
				info.min_nits            = d.MinLuminance;
				info.max_nits            = d.MaxLuminance;
				info.max_full_frame_nits = d.MaxFullFrameLuminance;
				info.sdr_white_nits      = info.hdr ? query_sdr_white_nits(d.DeviceName) : 80.0f;
			}
		}

		if (!(info == display_info))
		{
			Log::get() << "[SwapChain] display: hdr=" << info.hdr
				<< " max_nits=" << info.max_nits
				<< " max_full_frame_nits=" << info.max_full_frame_nits
				<< " sdr_white_nits=" << info.sdr_white_nits << Log::endl;
			display_info = info;
		}
	}

	void SwapChain::resize(ivec2 size)
	{
		if (size.x < 64) size.x = 64;
		if (size.y < 64) size.y = 64;

		if (size.x == logical_size.x && size.y == logical_size.y)
			return;

		// Fast path: the backbuffers are big enough, only the visible region changes.
		if (oversized && size.x <= capacity.x && size.y <= capacity.y)
		{
			logical_size = size;
			return;
		}

		// Slow path: outgrew the allocation. While the user drags the window edge, jump
		// straight to the monitor size so the rest of the drag never lands here again;
		// trim_if_idle() shrinks it back afterwards (a big buffer costs ~4 ms/frame in
		// the compositor, 166 vs 600+ fps).
		last_resize_tick = GetTickCount64();
		ivec2 new_capacity = size;
		if (oversized)
		{
			new_capacity = ivec2((size.x + 255) & ~255, (size.y + 255) & ~255);
			if (HMONITOR monitor = MonitorFromWindow(static_cast<HWND>(native_window), 2 /* MONITOR_DEFAULTTONEAREST: macros aren't exported by the d3d12 module */))
			{
				MONITORINFO mi = { sizeof(mi) };
				if (GetMonitorInfoW(monitor, &mi))
				{
					new_capacity.x = std::max<int>(new_capacity.x, mi.rcMonitor.right - mi.rcMonitor.left);
					new_capacity.y = std::max<int>(new_capacity.y, mi.rcMonitor.bottom - mi.rcMonitor.top);
				}
			}
		}
		logical_size = size;
		reallocate(new_capacity);
	}

	void SwapChain::trim_if_idle()
	{
		if (!oversized)
			return;
		const ivec2 want((logical_size.x + 255) & ~255, (logical_size.y + 255) & ~255);
		if (capacity.x <= want.x && capacity.y <= want.y)
			return;
		if (GetTickCount64() - last_resize_tick < 300)
			return;
		reallocate(want);
	}

	void SwapChain::reallocate(ivec2 new_capacity)
	{
		for (auto type : magic_enum::enum_values<CommandListType>())
			device.get_queue(type)->signal_and_wait();

		for (auto&& f : frames)
			f.render_target = nullptr;

		// Without oversizing the buffers must match the window exactly, otherwise the
		// compositor scales them.
		capacity = new_capacity;

		desc.BufferDesc.Width = capacity.x;
		desc.BufferDesc.Height = capacity.y;
		swap_chain->ResizeBuffers(desc.BufferCount,
			desc.BufferDesc.Width,
			desc.BufferDesc.Height,
			desc.BufferDesc.Format,
			desc.Flags);
		on_change();
	}
}