module HAL:Impl;

import :Debug;
import :Streamline;
import :NRD;
import d3d12;
import windows;
import wrl;

namespace HAL
{
    void enable_gpu_debug()
    {
        ComPtr<ID3D12DeviceRemovedExtendedDataSettings> dred_settings;
        (D3D12GetDebugInterface(IID_PPV_ARGS(&dred_settings)));

        if (dred_settings)
        {
            dred_settings->SetAutoBreadcrumbsEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
            dred_settings->SetPageFaultEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
        }

        ComPtr<ID3D12Debug> debug_controller;
        ComPtr<ID3D12Debug1> debug_controller1;

        if constexpr (Debug::check_errors)
            if (succeeded(D3D12GetDebugInterface(IID_PPV_ARGS(&debug_controller))))
            {
                debug_controller->QueryInterface(IID_PPV_ARGS(&debug_controller1));
                debug_controller->EnableDebugLayer();

                // GPU-based validation. Off by default -- it costs a large
                // multiple of frame time, so it is a deliberate session, not a
                // background setting.
                //
                // Worth turning on for the class of bug the CPU debug layer
                // structurally cannot see: it validates the DESCRIPTOR a shader
                // actually dereferences against the resource's live layout, which
                // is how #1358 (UAV descriptor against a SHADER_RESOURCE layout)
                // and #939/#940 (unbound slot or member reading descriptor 0)
                // were found. The CPU layer only checks declared state at bind
                // time and sees none of it.
                //
                // It also access-violates inside ExecuteIndirect(DISPATCH_RAYS),
                // so DDGI's indirect probe trace and
                // Core.RTX::MaterialTester_IndirectDispatch crash while it's on.
                // if (debug_controller1)
                //     debug_controller1->SetEnableGPUBasedValidation(true);
            }

    }

    void enable_shader_model()
    {
        const UUID _D3D12ExperimentalShaderModels = { /* 76f5573e-f13a-40f5-b297-81ce9e18933f */
            0x76f5573e,
            0xf13a,
            0x40f5,
            { 0xb2, 0x97, 0x81, 0xce, 0x9e, 0x18, 0x93, 0x3f }
        };

        //    D3D12EnableExperimentalFeatures(1, &_D3D12ExperimentalShaderModels, nullptr, nullptr);
    }

    void init()
    {
        // Must run before any D3D12 call (enable_gpu_debug() below counts) and
        // before adapter enumeration. Failure is non-fatal.
        Nvidia::Streamline::get();

        // Bring-up smoke test only (see [[project-nrd-integration]] Phase 1)
        // -- CreateInstance() is pure CPU-side, no device needed.
        Nvidia::NRD::get().smoke_test();

        enable_gpu_debug();
        enable_shader_model();
    }
}