module HAL:ShaderCompiler;
import wrl;
import Core;

import windows;       // COM base types (IUnknown, INoMarshal), LPCWSTR
import dxc;
import crc32c;

// Shader reflection is the only D3D12-coupled part of compilation (it uses the
// ID3D12ShaderReflection / ID3D12LibraryReflection interfaces).  It is split out
// behind this seam so the common compile path stays backend-neutral:
//   * D3D12  build: D3D12/HAL.D3D12.ShaderReflection.cpp  (real reflection)
//   * Vulkan build: Vulkan/HAL.Vulkan.ShaderReflection.cpp (stub for now)
// Both are implementation units of `module HAL:ShaderCompiler`, so this
// declaration has module linkage and is visible to whichever one is compiled.
namespace HAL
{
	void reflect_shader(IDxcUtils* library, const DxcBuffer& reflection_buffer,
						const std::string& entry_point, const std::set<std::string>& included_names,
						CompiledShader& out);

	// Backend-specific extra DXC compilation flags.
	// D3D12 backend: returns {} (no-op).
	// Vulkan backend: returns { L"-spirv", L"-fvk-use-dx-layout", ... }.
	std::vector<std::wstring> get_extra_compile_args(const std::string& target);
}

#define DXC_MICROCOM_REF_FIELD(ref_count)                                        \
  volatile std::atomic_int ref_count = {0};
#define DXC_MICROCOM_ADDREF_IMPL(ref_count)                                      \
  ULONG AddRef() override {                                  \
	return (ULONG)++ref_count;                                                   \
  }
#define DXC_MICROCOM_ADDREF_RELEASE_IMPL(ref_count)                              \
  DXC_MICROCOM_ADDREF_IMPL(ref_count)                                            \
  ULONG Release() override {                                 \
	ULONG result = (ULONG)--ref_count;                                           \
	if (result == 0)                                                           \
	  delete this;                                                             \
	return result;                                                             \
  }

	template<typename TObject>
	HRESULT basic_query_interface_recurse(TObject* self, const IID& iid, void** object)
	{
		return to_native(WinResult::NoInterface);
	}
	template<typename TObject, typename TInterface, typename... Ts>
	HRESULT basic_query_interface_recurse(TObject* self, const IID& iid, void** object)
	{
		if (object == nullptr) return to_native(WinResult::BadPointer);
		if (IsEqualGUID(iid, __uuidof(TInterface)))
		{
			*(TInterface**)object = self;
			self->AddRef();
			return to_native(WinResult::None);
		}
		return basic_query_interface_recurse<TObject, Ts...>(self, iid, object);
	}
	template<typename... Ts, typename TObject>
	HRESULT basic_query_interface(TObject* self, const IID& iid, void** object)
	{
		if (object == nullptr) return to_native(WinResult::BadPointer);

		// Support INoMarshal to void GIT shenanigans.
		if (IsEqualGUID(iid, __uuidof(IUnknown)) ||
			IsEqualGUID(iid, __uuidof(INoMarshal)))
		{
			*object = reinterpret_cast<IUnknown*>(self);
			reinterpret_cast<IUnknown*>(self)->AddRef();
			return to_native(WinResult::None);
		}

		return basic_query_interface_recurse<TObject, Ts...>(self, iid, object);
	}

namespace HAL
{
	namespace API
	{
		class DxilShaderInclude : public IDxcIncludeHandler
		{
			HAL::ShaderInclude* includer;
			IDxcUtils* library;
			std::set<std::unique_ptr<std::string>> includes;
		public:
			// File stems of everything included; a table's generated header is
			// named after its slot, which is how SPIR-V reflection maps the push
			// constant indices it finds back to SlotIDs.
			std::set<std::string> included_names;
		private:
			DXC_MICROCOM_REF_FIELD(ref_count)
		public:
			DxilShaderInclude(HAL::ShaderInclude* includer, IDxcUtils* library) : includer(includer), library(library)
			{
			}

			DXC_MICROCOM_ADDREF_RELEASE_IMPL(ref_count)
				virtual ~DxilShaderInclude() {}
			HRESULT QueryInterface(const IID& riid, void** object)
			{
				return basic_query_interface<::IDxcIncludeHandler>(this, riid, object);
			}

			virtual HRESULT LoadSource(
				LPCWSTR include_name,          // Candidate filename.
				IDxcBlob** include_source  // Resultant source object for included file, nullptr if not found.
			) override
			{
				if (!includer)
				{
					return to_native(WinResult::Fail);
				}

				auto data = includer->load_file(convert(include_name));

				if (!data)
				{
					return to_native(WinResult::Fail);
				}

				auto data_ptr = reinterpret_cast<const void*>(data->data());
				auto bytes = static_cast<unsigned int>(data->size());
				includes.insert(std::move(data));
				included_names.insert(std::filesystem::path(include_name).stem().string());
				ComPtr<IDxcBlobEncoding> include_source_blob;
				library->CreateBlobFromPinned((LPBYTE)data_ptr, bytes, std::to_underlying(CodePage::Ansi), &include_source_blob);
				*include_source = include_source_blob.Detach();
				return to_native(WinResult::None);
			}
		};
	}

	// Rewrites every Log("format string", ...) call in already-preprocessed
	// HLSL text (macros expanded, includes flattened -- see the preprocess
	// pass in compile_shader) into Log(<id>u, ...), where id is a hash of
	// the format string, and registers {id, format string} with
	// DebugLogStrings for CommandList::print_debug() to format on readback.
	//
	// This can only run on *preprocessed* text. A raw string literal isn't a
	// valid argument to any Log() overload, so a Log("...") call reached
	// through a macro would never resolve if we scanned each #include'd
	// file's raw text separately (macros aren't expanded per-file, only
	// once DXC assembles and preprocesses the whole translation unit) --
	// and running a real (type-checking) compile on the *original* source to
	// find these calls isn't an option either, since it would just fail on
	// the string literal before we get the chance to rewrite it.
	//
	// found_formats collects this call's own discoveries (as well as
	// registering each one into the live DebugLogStrings singleton
	// immediately) so the caller can attach them to the CompiledShader it
	// returns -- the shader cache (Shader<T>::SERIALIZE, HAL.Shader.ixx) can
	// load a cached blob straight from disk without ever calling
	// compile_shader again, and DebugLogStrings is in-memory only, so
	// without persisting them here too a cache hit would leave every Log()
	// readback showing "unregistered log id" instead of the real message.
	static std::string rewrite_debug_log_strings(std::string text, std::unordered_map<uint32_t, std::string>& found_formats)
	{
		const std::string needle = "Log(";
		if (!text.contains(needle))
			return text;

		std::string result;
		result.reserve(text.size());

		size_t pos = 0;
		while (true)
		{
			size_t call = text.find(needle, pos);
			if (call == std::string::npos)
			{
				result.append(text, pos, text.size() - pos);
				break;
			}

			size_t quote = call + needle.size();
			while (quote < text.size() && (text[quote] == ' ' || text[quote] == '\t' || text[quote] == '\n' || text[quote] == '\r'))
				++quote;

			if (quote >= text.size() || text[quote] != '"')
			{
				// Not a Log("...") call -- a differently-typed first arg, or
				// an unrelated function that happens to also be named Log.
				// Leave it untouched and keep scanning past "Log(".
				result.append(text, pos, quote - pos);
				pos = quote;
				continue;
			}

			size_t str_end = quote + 1;
			while (str_end < text.size() && text[str_end] != '"')
				str_end += (text[str_end] == '\\' && str_end + 1 < text.size()) ? 2 : 1;

			if (str_end >= text.size())
			{
				// Unterminated string literal -- leave as-is; the real
				// compile pass will report the actual syntax error.
				result.append(text, pos, text.size() - pos);
				break;
			}

			std::string fmt = text.substr(quote + 1, str_end - quote - 1);
			uint32_t id = crc32c::Crc32c(fmt);
			DebugLogStrings::get().register_format(id, fmt);
			found_formats.try_emplace(id, std::move(fmt));

			result.append(text, pos, call - pos);
			result += "Log(";
			result += std::to_string(id);
			result += "u";

			pos = str_end + 1; // resume right after the closing quote
		}

		return result;
	}

	// True once `text` contains DebugInfo's own accessor -- pulled in
	// either directly (a shader that calls GetDebugInfo() itself, old
	// style) or transitively through something else the shader includes
	// (e.g. any table bound to a slot, as DebugInfo
	// itself is). Its own definition, wherever it came from, is
	// necessarily the first occurrence of the text "GetDebugInfo()" --
	// anything else referencing it, this shim included, has to already be
	// textually below it (DXC resolves identifiers top-to-bottom like C).
	static bool has_debug_info(const std::string& text)
	{
		return text.contains("GetDebugInfo()");
	}

	// Gives shader authors a bare Log("fmt", args...) call -- no
	// GetDebugInfo() prefix, no manual #include, no manual asuint() -- by
	// forwarding to DebugInfo's own member Log() overloads
	// (sources/HAL/SIG/defaultlayout.prism). Called on text that
	// compile_shader has already made sure contains "GetDebugInfo()" (see
	// has_debug_info and the retry-with-#include-then-reflatten path
	// around the preprocess pass below) -- inserting the wrapper is the
	// easy, purely-textual part; getting DebugInfo.h into the flattened
	// text safely in the first place is the part that needs a real
	// preprocess pass, not string surgery -- see the comment there.
	static std::string insert_debug_log_wrapper(std::string text)
	{
		// LogArg + templated Log(id, T0, T1, ...) (HLSL 2021 -- see -HV 2021
		// in compilation_arguments below): lets a call site pass a typed
		// value directly, Log("dist=%f", dist), instead of requiring
		// asuint(dist) at every call. LogArg is what actually picks the
		// bit-reinterpretation per argument type; the %f/%u/%d/%x in the
		// format string still separately drives how the CPU side re-reads
		// those bits at print time -- LogArg only has to get the bits
		// *in*, not know what they mean.
		//
		// LogWrite4 exists because ConstantBuffer<T>'s transparent member
		// forwarding (GetDebugInfo().Log(...) working as if GetDebugInfo()
		// returned a DebugInfo directly, not a ConstantBuffer<DebugInfo>)
		// does not participate correctly in name lookup from inside a
		// template body -- DXC rejects it there ("no known conversion from
		// 'ConstantBuffer<DebugInfo>' to 'DebugInfo'") even though the
		// identical call compiles fine in ordinary, non-generic code. The
		// templates below never touch GetDebugInfo() directly; they only
		// ever call this one plain (non-template) function that does.
		static const std::string wrapper =
			"uint LogArg(uint v) { return v; }\n"
			"uint LogArg(int v) { return uint(v); }\n"
			"uint LogArg(float v) { return asuint(v); }\n"
			"void LogWrite4(uint id, uint4 args) { GetDebugInfo().Log(id, args.x, args.y, args.z, args.w); }\n"
			"void Log(uint id) { LogWrite4(id, uint4(0, 0, 0, 0)); }\n"
			"template<typename T0>\n"
			"void Log(uint id, T0 a0) { LogWrite4(id, uint4(LogArg(a0), 0, 0, 0)); }\n"
			"template<typename T0, typename T1>\n"
			"void Log(uint id, T0 a0, T1 a1) { LogWrite4(id, uint4(LogArg(a0), LogArg(a1), 0, 0)); }\n"
			"template<typename T0, typename T1, typename T2>\n"
			"void Log(uint id, T0 a0, T1 a1, T2 a2) { LogWrite4(id, uint4(LogArg(a0), LogArg(a1), LogArg(a2), 0)); }\n"
			"template<typename T0, typename T1, typename T2, typename T3>\n"
			"void Log(uint id, T0 a0, T1 a1, T2 a2, T3 a3) { LogWrite4(id, uint4(LogArg(a0), LogArg(a1), LogArg(a2), LogArg(a3))); }\n";

		size_t def = text.find("GetDebugInfo()");
		ASSERT(def != std::string::npos && "insert_debug_log_wrapper called before DebugInfo.h was confirmed present");
		if (def == std::string::npos)
			return text;

		size_t line_end = text.find('\n', def);
		size_t insert_pos = (line_end == std::string::npos) ? text.size() : line_end + 1;
		text.insert(insert_pos, wrapper);
		return text;
	}

	const CLSID _CLSID_DxcCompiler = {
	   0x73e22d93,
	   0xe6ce,
	   0x47f3,
	   {0xb5, 0xbf, 0xf0, 0x66, 0x4f, 0x39, 0xc1, 0xb0} };

	// {6245D6AF-66E0-48FD-80B4-4D271796748C}
	const GUID _CLSID_DxcLibrary = {
	   0x6245d6af,
	   0x66e0,
	   0x48fd,
	   {0x80, 0xb4, 0x4d, 0x27, 0x17, 0x96, 0x74, 0x8c} };

	// Compiles run on many threads: one message box at a time, so the fix for one error is made before the next is shown.
	static void report_compile_error(const std::string& message, bool show_box)
	{
		Log::get() << Log::level_error << message << Log::endl;

		if (Application::test_mode || !show_box)
			return;

		static std::mutex m;
		std::lock_guard<std::mutex> g(m);
		show_error(message.c_str());
	}

	// Preprocess-only pass (-P): DXC expands every macro and flattens every
	// #include into one string, with NO semantic/type checking -- so a
	// Log("format string", ...) call reached through any number of macro
	// layers or nested includes shows up here as plain literal text exactly
	// once, and a bare string-literal argument (which the real compile
	// would reject -- no Log() overload takes a string) causes no error at
	// this stage. See DXC_OUT_HLSL in dxcapi.h ("Compile() with -P").
	// Returns nullopt (having already logged/shown the error, matching
	// compile_shader's existing error path) on failure.
	static std::optional<std::string> run_preprocess_pass(IDxcCompiler3* compiler, const std::string& text,
		const std::vector<LPCWSTR>& base_args, IDxcIncludeHandler* include_handler, const std::string& file_name,
		std::string* errors, bool show_box)
	{
		DxcBuffer buffer{ .Ptr = text.data(), .Size = text.size(), .Encoding = std::to_underlying(CodePage::Utf8) };

		std::vector<LPCWSTR> args = base_args;
		args.push_back(L"-P");

		Microsoft::WRL::ComPtr<IDxcResult> result{};
		HRESULT hr = compiler->Compile(&buffer, args.data(), static_cast<uint32_t>(args.size()), include_handler, IID_PPV_ARGS(&result));

		result->GetStatus(&hr);
		if (failed(hr))
		{
			IDxcBlobEncoding* error;
			result->GetErrorBuffer(&error);

			std::string info_log;
			info_log.assign(static_cast<const char*>(error->GetBufferPointer()), static_cast<const char*>(error->GetBufferPointer()) + error->GetBufferSize());

			if (errors)
			{
				*errors = std::move(info_log);
				return std::nullopt;
			}

			std::string error_msg = "Shader Preprocess Error:\n";
			error_msg += file_name + "\n";
			error_msg.append(info_log);
			report_compile_error(error_msg, show_box);
			return std::nullopt;
		}

		ComPtr<IDxcBlob> blob;
		result->GetOutput(DXC_OUT_HLSL, IID_PPV_ARGS(&blob), nullptr);
		return std::string(static_cast<const char*>(blob->GetBufferPointer()), blob->GetBufferSize());
	}

	std::optional<CompiledShader>  ShaderCompiler::compile_shader_file(std::string filename, std::vector < HAL::ShaderMacro> macros, std::string target, std::string entry_point, ShaderOptions options, HAL::ShaderInclude* includer, bool show_box)
	{
		auto data = includer->load_file(filename);
		// Some editors save by deleting the file and writing a new one.
		if (!data)
		{
			report_compile_error("Shader file not found: " + filename, show_box);
			return {};
		}
		return compile_shader(*data, macros, target, entry_point, options, includer, filename, nullptr, show_box);
	}
	//

	std::optional<CompiledShader>  ShaderCompiler::compile_shader(std::string shader_text, std::vector < HAL::ShaderMacro> macros, std::string target, std::string entry_point, ShaderOptions options, HAL::ShaderInclude* includer, std::string file_name, std::string* errors, bool show_box)
	{
		if (file_name.empty())
			file_name = "shaders/unknown";

		// Kept around for the debug-log #include retry below: needs to
		// re-preprocess the *original* source with an #include added, not
		// the already-flattened text shader_text gets reassigned to further
		// down (see the comment there for why).
		const std::string original_shader_text = shader_text;

		ResourceFileDepender dep;
		HAL::ShaderInclude in(file_name, dep);

		if (!includer)includer = &in;

		// Of its own for each compile: a compiler object must not be used by two threads at once.
		ComPtr<IDxcCompiler3> compiler;
		ComPtr<IDxcUtils> library;
		DxcDllHelper.CreateInstance(_CLSID_DxcCompiler, compiler.GetAddressOf());
		DxcDllHelper.CreateInstance(_CLSID_DxcLibrary, library.GetAddressOf());

		std::vector<std::wstring> vdefines;
		std::vector<LPCWSTR> vargs;

		std::vector<DxcDefine> defines;

		for (auto& m : macros)
		{
			vdefines.push_back(convert(m.name));
			vdefines.push_back(convert(m.value));
		}

		int i = 0;
		for (auto& m : macros)	defines.push_back(DxcDefine{ vdefines[i++].c_str(), vdefines[i++].c_str() });

		std::wstring build_macro = L"BUILD_FUNC_" + convert(entry_point);
		std::wstring build_def = L"1";

		defines.push_back(DxcDefine{ build_macro.c_str(), build_def.c_str() });

		std::wstring no_macro = L"NO_GLOBAL";
		std::wstring no_def = L"1";

		if (target.find("lib") == 0)
		{
			defines.push_back(DxcDefine{ no_macro.c_str(), no_def.c_str() });
		}

		DxcBuffer source_buffer
		{
			.Ptr = shader_text.data(),
			.Size = shader_text.size(),
			.Encoding = std::to_underlying(CodePage::Utf8),
		};
		std::vector<std::wstring> compilation_arguments;

		if (entry_point.size())
		{
			compilation_arguments.emplace_back(L"-E");
			compilation_arguments.emplace_back(convert(entry_point));
		}
		compilation_arguments.emplace_back(L"-T");
		compilation_arguments.emplace_back(convert(target));

		compilation_arguments.emplace_back(L"-HV");
		compilation_arguments.emplace_back(L"2021");

		compilation_arguments.emplace_back(L"-no-warnings");
		compilation_arguments.emplace_back(L"-O3");

		// Backend-specific extra flags (e.g. "-spirv" for Vulkan).
		// Defined in D3D12/HAL.D3D12.ShaderReflection.cpp (returns {})
		// and Vulkan/HAL.Vulkan.ShaderReflection.cpp (returns SPIR-V flags).
		for (auto& extra : get_extra_compile_args(target))
			compilation_arguments.push_back(extra);

		{
			// -enable-16bit-types makes `half` a native 16-bit type in DXIL instead of a
			// min-precision alias.  Without it, the DXIL validator rejects bitcast operations
			// on `half` (e.g. in FFX denoiser shaders that use asuint(half)).
			// For SPIRV targets we must NOT set this flag: DXC would emit native
			// OpTypeImage %half which violates VUID-StandaloneSpirv-OpTypeImage-04656
			// (sampled-image component type must be 32-bit).  The Vulkan shaders instead
			// handle float16 via explicit #ifdef __spirv__ + float16_t aliases.
			bool is_spirv = std::any_of(compilation_arguments.begin(), compilation_arguments.end(),
				[](const std::wstring& a) { return a == L"-spirv"; });
			if (!is_spirv)
				compilation_arguments.push_back(L"-enable-16bit-types");
		}

		for (auto& m : defines)
		{
			compilation_arguments.push_back(std::wstring(L"-D") + std::wstring(m.Name) + L"=" + m.Value);
		}
		std::vector<LPCWSTR> native_compilation_arguments;

		for (auto& e : compilation_arguments)
		{
			native_compilation_arguments.emplace_back(e.c_str());
		}

		API::DxilShaderInclude dxil_include(includer, library.Get());
		dxil_include.AddRef();

		std::unordered_map<uint32_t, std::string> debug_log_formats;

		// rewrite_debug_log_strings needs already-preprocessed text (see its
		// own comment for why), so run the preprocess pass, rewrite any
		// Log("...") calls it finds into Log(<id>u, ...), and -- if any
		// were found and DebugInfo.h isn't already part of the flattened
		// text -- get it in there and insert the small forwarding shim
		// (LogArg/LogWrite4/templated Log(), see insert_debug_log_wrapper)
		// before the real compile below ever sees the result.
		//
		// Skipped when the caller wants the errors (editor diagnostics): the
		// flattened text carries no #line markers, so DXC would report lines
		// of the flattened buffer instead of the caller's source. Shaders
		// using Log("...") strings don't compile unrewritten, so there that
		// shows up as an error.
		if (!errors)
		{
			auto preprocessed = run_preprocess_pass(compiler.Get(), shader_text, native_compilation_arguments, &dxil_include, file_name, errors, show_box);
			if (!preprocessed)
				return {};

			shader_text = rewrite_debug_log_strings(std::move(*preprocessed), debug_log_formats);

			if (!debug_log_formats.empty() && !has_debug_info(shader_text))
			{
				// Don't splice #include "autogen/DebugInfo.h" straight into
				// this already-flattened text and call it done: that starts
				// a second, independent preprocessing context in the real
				// compile pass below, which has no memory of what the first
				// -P pass already resolved -- so anything DebugInfo.h pulls
				// in (its own layout, e.g.) that the shader *also* already
				// depends on some other way ends up defined twice, same
				// class of bug as calling GetDebugInfo() before it exists
				// (see insert_debug_log_wrapper), just one level removed and
				// on a dependency instead of DebugInfo.h itself. Preprocess
				// the *original* source again with the #include added, so
				// the one unified -P pass naturally dedupes everything the
				// normal way (the same way a shader manually writing that
				// #include itself already works).
				std::string augmented = "#include \"autogen/DebugInfo.h\"\n" + original_shader_text;
				auto reflattened = run_preprocess_pass(compiler.Get(), augmented, native_compilation_arguments, &dxil_include, file_name, errors, show_box);
				if (!reflattened)
					return {};

				shader_text = rewrite_debug_log_strings(std::move(*reflattened), debug_log_formats);
			}

			if (!debug_log_formats.empty())
				shader_text = insert_debug_log_wrapper(std::move(shader_text));

			source_buffer.Ptr = shader_text.data();
			source_buffer.Size = shader_text.size();
		}

		Microsoft::WRL::ComPtr<IDxcResult> compiled_shader_buffer{};
		HRESULT hr = compiler->Compile(&source_buffer,
			native_compilation_arguments.data(),
			static_cast<uint32_t>(native_compilation_arguments.size()),
			&dxil_include,
			IID_PPV_ARGS(&compiled_shader_buffer));

		compiled_shader_buffer->GetStatus(&hr);
		if (failed(hr))
		{
			IDxcBlobEncoding* error;
			hr = compiled_shader_buffer->GetErrorBuffer(&error);

			std::string info_log;
			info_log.assign(static_cast<const char*>(error->GetBufferPointer()), static_cast<const char*>(error->GetBufferPointer()) + error->GetBufferSize());

			if (errors)
			{
				// DXC names the unnamed source buffer "hlsl.hlsl"; report it
				// under the caller's file name so locations can be matched.
				static constexpr std::string_view buffer_name = "hlsl.hlsl:";
				for (size_t at = info_log.find(buffer_name); at != std::string::npos; at = info_log.find(buffer_name, at))
				{
					info_log.replace(at, buffer_name.size() - 1, file_name);
					at += file_name.size() + 1;
				}

				*errors = std::move(info_log);
				return {};
			}

			std::string error_msg = "Shader Compiler Error:\n";
			error_msg += file_name + "\n";
			error_msg.append((info_log));
			report_compile_error(error_msg, show_box);
			return {};
		}
		ComPtr<IDxcBlob> result_blob;
		compiled_shader_buffer->GetResult(&result_blob);

		CompiledShader blob_str;
		blob_str.blob.assign(static_cast<std::byte*>(result_blob->GetBufferPointer()), static_cast<std::byte*>(result_blob->GetBufferPointer()) + result_blob->GetBufferSize());

		ComPtr<IDxcBlob> reflection_blob{};
		compiled_shader_buffer->GetOutput(DXC_OUT_REFLECTION, IID_PPV_ARGS(&reflection_blob), nullptr);

		// SPIR-V compiles (-spirv) produce no DXC_OUT_REFLECTION blob.
		const DxcBuffer reflection_buffer
		{
			.Ptr = reflection_blob ? reflection_blob->GetBufferPointer() : nullptr,
			.Size = reflection_blob ? reflection_blob->GetBufferSize() : 0
		};

		// Backend-specific: D3D12 uses ID3D12ShaderReflection to extract per-pass
		// constant-buffer slot usage; Vulkan stubs this for now (Phase 4 will use
		// SPIR-V reflection).  See reflect_shader() seam at top of this TU.
		reflect_shader(library.Get(), reflection_buffer, entry_point, dxil_include.included_names, blob_str);
		blob_str.entry_point = entry_point; // store so pipeline creation can use it
		blob_str.debug_log_formats = std::move(debug_log_formats);
		return std::move(blob_str);
	}

	ShaderCompiler::ShaderCompiler()
	{
		DxcDllHelper.Initialize();
	}
}
