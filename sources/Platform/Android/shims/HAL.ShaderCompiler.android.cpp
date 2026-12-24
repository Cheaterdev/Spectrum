// Android stand-in for HAL/DXC/DXC.ShaderCompiler.cpp. There is no DXC on the phone and no
// shaders are shipped yet, so nothing can be compiled: every request is logged and answers
// "no result", which callers already treat as a failed compile. When precompiled SPIR-V blobs
// exist, this is where they get loaded instead.
module HAL:ShaderCompiler;

namespace HAL
{
    ShaderCompiler::ShaderCompiler() {}

    std::optional<CompiledShader> ShaderCompiler::compile_shader(
        std::string shaderText, std::vector<ShaderMacro> macros, std::string target, std::string entry_point,
        ShaderOptions options, ShaderInclude* includer, std::string file_name, std::string* errors)
    {
        const std::string message = "no shader compiler on Android (entry '" + entry_point + "', file '" + file_name + "')";
        if (errors)
            *errors = message;
        else
            Log::get() << Log::level_warning << message << Log::endl;
        return std::nullopt;
    }

    std::optional<CompiledShader> ShaderCompiler::compile_shader_file(
        std::string filename, std::vector<ShaderMacro> macros, std::string target, std::string entry_point,
        ShaderOptions options, ShaderInclude* includer)
    {
        Log::get() << Log::level_warning << "no shader compiler on Android (file '" << filename << "')" << Log::endl;
        return std::nullopt;
    }
}
