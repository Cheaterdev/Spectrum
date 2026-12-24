module HAL:ShaderCompiler;

import wrl;
import Core;
import d3d12;        // ID3D12ShaderReflection / ID3D12LibraryReflection
import dxc;
import :Slots;       // get_slot

// D3D12 implementation of the reflect_shader() seam declared in
// DXC/DXC.ShaderCompiler.cpp.  Extracts per-pass constant-buffer slot usage from
// the DXIL reflection blob.  This is the only D3D12-coupled part of shader
// compilation, kept here so the DXC compile path itself stays backend-neutral.

namespace HAL
{
    void reflect_shader(IDxcUtils* library, const DxcBuffer& reflection_buffer,
                        const std::string& entry_point, const std::set<std::string>& /*included_names*/,
                        CompiledShader& blob_str)
    {
        if (entry_point.size())
        {
            blob_str.functions.emplace_back();
            auto& f = blob_str.functions.back();

            ComPtr<ID3D12ShaderReflection> shader_reflection{};
            library->CreateReflection(&reflection_buffer, IID_PPV_ARGS(&shader_reflection));
            D3D12_SHADER_DESC shader_desc{};
            shader_reflection->GetDesc(&shader_desc);
            f.name = entry_point;
            f.wname = convert(f.name);
            for (uint i = 0; i < shader_desc.ConstantBuffers; i++)
            {
                ID3D12ShaderReflectionConstantBuffer* cb = shader_reflection->GetConstantBufferByIndex(i);
                D3D12_SHADER_BUFFER_DESC shader_buffer_desc{};
                cb->GetDesc(&shader_buffer_desc);

                std::string cb_name = shader_buffer_desc.Name;
                if (cb_name.starts_with("pass_"))
                {
                    cb_name = cb_name.substr(5);
                    auto slot_id = get_slot(cb_name);
                    if (slot_id)
                        f.slots.merge(slot_id.value());
                }
            }
        }
        else
        {
            ComPtr<ID3D12LibraryReflection> library_reflection{};
            auto hr3 = library->CreateReflection(&reflection_buffer, IID_PPV_ARGS(&library_reflection));

            D3D12_LIBRARY_DESC shader_desc{};
            library_reflection->GetDesc(&shader_desc);

            for (uint i = 0; i < shader_desc.FunctionCount; i++)
            {
                ID3D12FunctionReflection* f = library_reflection->GetFunctionByIndex(i);
                D3D12_FUNCTION_DESC function_desc{};
                f->GetDesc(&function_desc);

                blob_str.functions.emplace_back();
                auto& rf = blob_str.functions.back();
                rf.name = function_desc.Name;
                rf.wname = convert(rf.name);

                for (uint i = 0; i < function_desc.ConstantBuffers; i++)
                {
                    ID3D12ShaderReflectionConstantBuffer* cb = f->GetConstantBufferByIndex(i);
                    D3D12_SHADER_BUFFER_DESC shader_buffer_desc{};
                    cb->GetDesc(&shader_buffer_desc);

                    std::string cb_name = shader_buffer_desc.Name;
                    if (cb_name.starts_with("pass_"))
                    {
                        cb_name = cb_name.substr(5);
                        auto slot_id = get_slot(cb_name);
                        if (slot_id)
                            rf.slots.merge(slot_id.value());
                    }
                }
            }
        }
    }

    // D3D12: no extra compile flags (produces DXIL, not SPIR-V).
    std::vector<std::wstring> get_extra_compile_args(const std::string& /*target*/)
    {
        return {};
    }
}
