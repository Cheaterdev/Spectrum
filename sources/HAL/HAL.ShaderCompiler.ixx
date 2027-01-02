export module HAL:ShaderCompiler;

import :API.ShaderCompiler;
import :Types;
import Core;

import :UsedSlots;

export namespace HAL
{
	struct CompiledFunction
	{
		std::string name;
		std::wstring wname;
		UsedSlots slots;

		SERIALIZE_DECL();
	};

	// Registry for shader debug Log() format strings. compile_shader
	// (DXC.ShaderCompiler.cpp) preprocesses each shader, rewrites every
	// Log("format", ...) call's literal string into a stable hash id, and
	// registers {id, format} here; CommandList::print_debug() looks the
	// format back up by id when it reads the GPU-written log entries back.
	struct DebugLogStrings : public singleton<DebugLogStrings>
	{
		void register_format(uint32_t id, std::string fmt);

		// Substitutes %u/%d/%f/%x/%% in the registered format string against
		// args.x/y/z/w in order (raw bits -- the format spec says how to
		// reinterpret them, not the caller). Falls back to printing the raw
		// id + args if id was never registered.
		std::string format(uint32_t id, uint4 args) const;

	private:
		DebugLogStrings() = default;
		friend class singleton<DebugLogStrings>;

		mutable std::mutex m;
		std::unordered_map<uint32_t, std::string> strings;
	};

	struct CompiledShader
	{
		std::vector<CompiledFunction> functions;
		binary blob;
		std::string entry_point; // name passed to -E (e.g. "CS", "VS", "PS")

		// Log("format", ...) id -> format string discovered while compiling
		// this shader (see rewrite_debug_log_strings, DXC.ShaderCompiler.cpp).
		// Persisted alongside the compiled blob because the shader cache
		// (Shader<T>::SERIALIZE, HAL.Shader.ixx) can load a cached blob
		// straight from disk without ever calling compile_shader again --
		// without this, DebugLogStrings (an in-memory-only registry) would
		// come back empty on a cache hit and every Log() readback would show
		// "unregistered log id" instead of the real message.
		std::unordered_map<uint32_t, std::string> debug_log_formats;

		SERIALIZE_DECL();
	};

	struct ShaderCompiler :public singleton<ShaderCompiler>, public API::ShaderCompiler
	{
		// errors: when given, a failed compile writes DXC's message there
		// instead of logging it and popping a message box (engine shader loads
		// rely on the box to pause for a fix before retrying).
		// show_box: false only logs the error.
		std::optional<CompiledShader> compile_shader(std::string shader_text, std::vector < ShaderMacro> macros, std::string target = "lib_6_3", std::string entry_point = "", ShaderOptions options = ShaderOptions::None, ShaderInclude* includer = nullptr, std::string file_name = "", std::string* errors = nullptr, bool show_box = true);
		std::optional<CompiledShader> compile_shader_file(std::string filename, std::vector < ShaderMacro> macros, std::string target = "lib_6_3", std::string entry_point = "", ShaderOptions options = ShaderOptions::None, ShaderInclude* includer = nullptr, bool show_box = true);

	private:
		ShaderCompiler();
		friend class singleton<ShaderCompiler>;
	};
}
