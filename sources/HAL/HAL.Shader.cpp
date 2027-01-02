module HAL:Shader;

static thread_local bool shader_errors_throw = false;

ShaderErrorsThrow::ShaderErrorsThrow() : outer(std::exchange(shader_errors_throw, true)) {}
ShaderErrorsThrow::~ShaderErrorsThrow() { shader_errors_throw = outer; }
bool ShaderErrorsThrow::active() { return shader_errors_throw; }

namespace HAL
{
	template<> const char* Shader<PixelShader>::compile_code = "ps_5_1";
	template<> const char* Shader<VertexShader>::compile_code = "vs_5_1";
	template<> const char* Shader<GeometryShader>::compile_code = "gs_5_1";
	template<> const char* Shader<DomainShader>::compile_code = "ds_5_1";
	template<> const char* Shader<HullShader>::compile_code = "hs_5_1";
	template<> const char* Shader<ComputeShader>::compile_code = "cs_5_1";

	template<> const char* Shader<LibraryShader>::compile_code = "";
	template<> const char* Shader<MeshShader>::compile_code = "";
	template<> const char* Shader<AmplificationShader>::compile_code = "";

	template<> const char* Shader<PixelShader>::compile_code_dxil = "ps_6_8";
	template<> const char* Shader<VertexShader>::compile_code_dxil = "vs_6_8";
	template<> const char* Shader<GeometryShader>::compile_code_dxil = "gs_6_8";
	template<> const char* Shader<DomainShader>::compile_code_dxil = "ds_6_8";
	template<> const char* Shader<HullShader>::compile_code_dxil = "hs_6_8";
	template<> const char* Shader<ComputeShader>::compile_code_dxil = "cs_6_8";

	template<> const char* Shader<MeshShader>::compile_code_dxil = "ms_6_8";
	template<> const char* Shader<AmplificationShader>::compile_code_dxil = "as_6_8";

	template<> const char* Shader<LibraryShader>::compile_code_dxil = "lib_6_8";

	const VertexShader::ptr VertexShader::null(new VertexShader());
	const PixelShader::ptr PixelShader::null(new PixelShader());
	const GeometryShader::ptr GeometryShader::null(new GeometryShader());
	const DomainShader::ptr DomainShader::null(new DomainShader());
	const HullShader::ptr HullShader::null(new HullShader());
	const ComputeShader::ptr ComputeShader::null(new ComputeShader());
	const LibraryShader::ptr LibraryShader::null(new LibraryShader());
	const MeshShader::ptr MeshShader::null(new MeshShader());
	const AmplificationShader::ptr AmplificationShader::null(new AmplificationShader());

	ShaderMacro::ShaderMacro(std::string name, std::string value /*= "1"*/)
	{
		this->name = name;
		this->value = value;
	}

	void mount_shader_folders()
	{
		auto folders = read_folder_list("../sources/shader_folders.txt");
		for (auto& [name, folder, files] : folders)
		{
			if (!std::filesystem::is_directory(folder))
				Log::get() << Log::level_error << "shader_folders.txt: no folder " << folder.string() << Log::endl;

			name = "shaders/" + name;
		}

		if (!folders.empty())
			FileSystem::get().register_provider(std::make_shared<MountedFolders>(folders));
	}

	ShaderInclude::ShaderInclude(std::string dir, ResourceFileDepender& _depender) : depender(_depender)
	{
		std::transform(dir.begin(), dir.end(), dir.begin(), [](char s)
			{
			if (s == '/') return '\\';
			return s;
			});
		this->dir = dir.substr(0, dir.find_last_of('\\')) + '\\';
	}

	std::unique_ptr<std::string> ShaderInclude::load_file(std::string name)
	{
		auto sig = name.find("autogen");
		if (sig != std::string::npos)
		{
			autogen.emplace_back(name);
		}

		// "../" is resolved in the name, not on disk: a shader's folder there can be anywhere (MountedFolders).
		auto find = [](const std::string& shader_name)
			{
				return FileSystem::get().get_file(std::filesystem::path(convert(shader_name)).lexically_normal());
			};

		auto file = find(dir + name);

		if (!file)
			file = find(name);

		std::filesystem::path p = name;

		while (!file)
		{
			file = find(dir + p.generic_string());

			if(!p.has_parent_path()) break;
			p = p.parent_path().parent_path() / p.filename();
		}

		if (!file)
		{
			return nullptr;
		}

		depender.add_depend(file);

		// See already_included's comment: the same physical file can arrive
		// here under two different literal spellings when reached through
		// includers nested at different depths. DXC's own pragma-once
		// tracking can't catch that since it never sees a shared identity,
		// so a repeat resolves here instead -- an empty (but successful)
		// blob satisfies the #include without re-emitting the file's
		// content a second time.
		if (!already_included.insert(file->file_name).second)
			return std::make_unique<std::string>();

		auto data = file->load_all();

		return std::make_unique<std::string>(std::move(data));
	}

	void LibraryShader::init() {}
	void PixelShader::init() {}
	void GeometryShader::init() {}
	void VertexShader::init() {}
	void HullShader::init() {}
	void DomainShader::init() {}
	void ComputeShader::init() {}
	void MeshShader::init() {}
	void AmplificationShader::init() {}

	template<class _shader_type>
	std::optional<CompiledShader> Shader<_shader_type>::compile_sources(const HAL::ShaderHeader& header, ResourceFileDepender& depender, bool show_box)
	{
		depender.clear();

		if (header.contains_text)
		{
			HAL::ShaderInclude in("shaders/", depender);
			return ShaderCompiler::get().compile_shader(header.file_name, header.macros, compile_code_dxil, header.entry_point, header.flags, &in, "", nullptr, show_box);
		}

		HAL::ShaderInclude in(header.file_name, depender);
		return ShaderCompiler::get().compile_shader_file(header.file_name, header.macros, compile_code_dxil, header.entry_point, header.flags, &in, show_box);
	}

	template<class _shader_type>
	std::shared_ptr<_shader_type> Shader<_shader_type>::load_native(const HAL::ShaderHeader& header, ResourceFileDepender& depender)
	{
		const bool show_box = !Application::test_mode && !ShaderErrorsThrow::active();
		std::optional<CompiledShader> res_blob;

		while (!res_blob)
		{
			res_blob = compile_sources(header, depender, show_box);

			// The first load has no older shader to keep, so the error's message box waits for a fix and this tries
			// again. With no compiler a failure is permanent: give back an empty shader instead of spinning.
			if (!res_blob && !ShaderCompiler::can_compile)
			{
				std::string macros;
				for (auto& m : header.macros)
					macros += " " + m.name + "=" + m.value;
				Log::get() << Log::level_error << "missing precompiled shader cache/" << get_backend_name() << "/" << hasher::file_name(header)
						   << ".bin: " << header.file_name << " " << header.entry_point << macros << Log::endl;

				auto empty = std::make_shared<_shader_type>();
				empty->header = header;
				return empty;
			}

			if (!res_blob && !show_box)
				throw std::runtime_error("shader does not compile: " + (header.contains_text ? std::string(compile_code_dxil) + " " + header.entry_point : header.file_name));
		}

		return create(header, std::move(*res_blob));
	}

	template<class _shader_type>
	std::shared_ptr<_shader_type> Shader<_shader_type>::create(const HAL::ShaderHeader& header, CompiledShader&& compiled)
	{
		auto result = std::make_shared<_shader_type>();
		result->header = header;
		result->blob = std::move(compiled);
		result->compile();
		result->own_id();
		result->hash = crc32(result->blob.blob);
		// Derived from DXC/D3D12 reflection on the compiled entry point(s),
		// not from which files got #included -- a shared .hlsl with multiple
		// entry points can't be told apart by file dependencies alone.
		for (auto& f : result->blob.functions)
			result->slots_usage.merge(f.slots);
		result->init();
		return result;
	}

	template<class _shader_type>
	std::shared_ptr<_shader_type> Shader<_shader_type>::compile_newer(ResourceFileDepender& depender) const
	{
		auto compiled = compile_sources(get_header(), depender, false);
		if (!compiled)
			return nullptr;

		auto result = create(get_header(), std::move(*compiled));
		Manager::load_succeeded(result, get_header(), depender);
		return result;
	}

	template<class _shader_type>
	void Shader<_shader_type>::adopt(const _shader_type& newer)
	{
		// A shader loaded later with the old code must not be taken for this one.
		if (blob_hash != newer.blob_hash)
			shader_ids.erase(blob_hash);

		blob = newer.blob;
		hash = newer.hash;
		blob_hash = newer.blob_hash;
		slots_usage = newer.slots_usage;
		this->set_file_depends(newer.get_file_depends());
	}

	template std::shared_ptr<PixelShader> Shader<PixelShader>::load_native(const ShaderHeader&, ResourceFileDepender&);
	template std::shared_ptr<VertexShader> Shader<VertexShader>::load_native(const ShaderHeader&, ResourceFileDepender&);
	template std::shared_ptr<GeometryShader> Shader<GeometryShader>::load_native(const ShaderHeader&, ResourceFileDepender&);
	template std::shared_ptr<DomainShader> Shader<DomainShader>::load_native(const ShaderHeader&, ResourceFileDepender&);
	template std::shared_ptr<HullShader> Shader<HullShader>::load_native(const ShaderHeader&, ResourceFileDepender&);
	template std::shared_ptr<ComputeShader> Shader<ComputeShader>::load_native(const ShaderHeader&, ResourceFileDepender&);
	template std::shared_ptr<LibraryShader> Shader<LibraryShader>::load_native(const ShaderHeader&, ResourceFileDepender&);
	template std::shared_ptr<MeshShader> Shader<MeshShader>::load_native(const ShaderHeader&, ResourceFileDepender&);
	template std::shared_ptr<AmplificationShader> Shader<AmplificationShader>::load_native(const ShaderHeader&, ResourceFileDepender&);

	template std::shared_ptr<PixelShader> Shader<PixelShader>::compile_newer(ResourceFileDepender&) const;
	template std::shared_ptr<VertexShader> Shader<VertexShader>::compile_newer(ResourceFileDepender&) const;
	template std::shared_ptr<GeometryShader> Shader<GeometryShader>::compile_newer(ResourceFileDepender&) const;
	template std::shared_ptr<DomainShader> Shader<DomainShader>::compile_newer(ResourceFileDepender&) const;
	template std::shared_ptr<HullShader> Shader<HullShader>::compile_newer(ResourceFileDepender&) const;
	template std::shared_ptr<ComputeShader> Shader<ComputeShader>::compile_newer(ResourceFileDepender&) const;
	template std::shared_ptr<LibraryShader> Shader<LibraryShader>::compile_newer(ResourceFileDepender&) const;
	template std::shared_ptr<MeshShader> Shader<MeshShader>::compile_newer(ResourceFileDepender&) const;
	template std::shared_ptr<AmplificationShader> Shader<AmplificationShader>::compile_newer(ResourceFileDepender&) const;
	template void Shader<PixelShader>::adopt(const PixelShader&);
	template void Shader<VertexShader>::adopt(const VertexShader&);
	template void Shader<GeometryShader>::adopt(const GeometryShader&);
	template void Shader<DomainShader>::adopt(const DomainShader&);
	template void Shader<HullShader>::adopt(const HullShader&);
	template void Shader<ComputeShader>::adopt(const ComputeShader&);
	template void Shader<LibraryShader>::adopt(const LibraryShader&);
	template void Shader<MeshShader>::adopt(const MeshShader&);
	template void Shader<AmplificationShader>::adopt(const AmplificationShader&);

	template<class _shader_type>
	template<class Archive>
	void Shader<_shader_type>::serialize(Archive& ar)
	{
		SAVE_PARENT(Manager);

		ar& NVP(blob);
		ar& NVP(hash);
		ar& NVP(slots_usage);

		IF_LOAD()
		{
			own_id();
			compile();
		}
	}

	FOR_EACH_ARCHIVE(SERIALIZE_INSTANTIATE, Shader<PixelShader>)
	FOR_EACH_ARCHIVE(SERIALIZE_INSTANTIATE, Shader<VertexShader>)
	FOR_EACH_ARCHIVE(SERIALIZE_INSTANTIATE, Shader<GeometryShader>)
	FOR_EACH_ARCHIVE(SERIALIZE_INSTANTIATE, Shader<DomainShader>)
	FOR_EACH_ARCHIVE(SERIALIZE_INSTANTIATE, Shader<HullShader>)
	FOR_EACH_ARCHIVE(SERIALIZE_INSTANTIATE, Shader<ComputeShader>)
	FOR_EACH_ARCHIVE(SERIALIZE_INSTANTIATE, Shader<LibraryShader>)
	FOR_EACH_ARCHIVE(SERIALIZE_INSTANTIATE, Shader<MeshShader>)
	FOR_EACH_ARCHIVE(SERIALIZE_INSTANTIATE, Shader<AmplificationShader>)
}
