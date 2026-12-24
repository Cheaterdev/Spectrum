module HAL:Shader;

namespace HAL
{

    template<> const char* Shader<pixel_shader>::compile_code = "ps_5_1";
    template<> const char* Shader<vertex_shader>::compile_code = "vs_5_1";
    template<> const char* Shader<geometry_shader>::compile_code = "gs_5_1";
    template<> const char* Shader<domain_shader>::compile_code = "ds_5_1";
    template<> const char* Shader<hull_shader>::compile_code = "hs_5_1";
    template<> const char* Shader<compute_shader>::compile_code = "cs_5_1";
	
	template<> const char* Shader<library_shader>::compile_code = "";
    template<> const char* Shader<mesh_shader>::compile_code = "";
    template<> const char* Shader<amplification_shader>::compile_code = "";

	

	template<> const char* Shader<pixel_shader>::compile_code_dxil = "ps_6_8";
	template<> const char* Shader<vertex_shader>::compile_code_dxil = "vs_6_8";
	template<> const char* Shader<geometry_shader>::compile_code_dxil = "gs_6_8";
	template<> const char* Shader<domain_shader>::compile_code_dxil = "ds_6_8";
	template<> const char* Shader<hull_shader>::compile_code_dxil = "hs_6_8";
	template<> const char* Shader<compute_shader>::compile_code_dxil = "cs_6_8";

    template<> const char* Shader<mesh_shader>::compile_code_dxil = "ms_6_8";
    template<> const char* Shader<amplification_shader>::compile_code_dxil = "as_6_8";

	
	template<> const char* Shader<library_shader>::compile_code_dxil = "lib_6_8";


    const vertex_shader::ptr vertex_shader::null(new vertex_shader());
    const pixel_shader::ptr pixel_shader::null(new pixel_shader());
    const geometry_shader::ptr geometry_shader::null(new geometry_shader());
    const domain_shader::ptr domain_shader::null(new domain_shader());
    const hull_shader::ptr hull_shader::null(new hull_shader());
    const compute_shader::ptr compute_shader::null(new compute_shader());
	const library_shader::ptr library_shader::null(new library_shader());
    const mesh_shader::ptr mesh_shader::null(new mesh_shader());
    const amplification_shader::ptr amplification_shader::null(new amplification_shader());



	shader_macro::shader_macro(std::string name, std::string value /*= "1"*/)
	{
		this->name = name;
		this->value = value;
	}




	shader_include::shader_include(std::string dir, resource_file_depender& _depender) : depender(_depender)
	{

		std::transform(dir.begin(), dir.end(), dir.begin(), [](char s) {
			if (s == '/') return '\\';
			return s;
			});
		this->dir = dir.substr(0, dir.find_last_of('\\')) + '\\';
	}

	std::unique_ptr<std::string> shader_include::load_file(std::string pFileName)
	{
		auto sig = pFileName.find("autogen");
		if (sig != std::string::npos)
		{
			autogen.emplace_back(pFileName);
		}

		std::string file_name = dir + pFileName;

		auto file = FileSystem::get().get_file(convert(file_name));
		
		if (!file)
			file = FileSystem::get().get_file(convert(pFileName));



		std::filesystem::path p = pFileName;

		while (!file)
		{
			std::string file_name2 = dir+p.generic_string();
			if (!file) file = FileSystem::get().get_file(convert(file_name2));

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
		auto canonical = file->file_name.lexically_normal();
		if (!already_included.insert(canonical).second)
			return std::make_unique<std::string>();

		auto data = file->load_all();

		return std::make_unique<std::string>(std::move(data));

	}


	void library_shader::init() {}
	void pixel_shader::init() {}
	void geometry_shader::init() {}
	void vertex_shader::init() {}
	void hull_shader::init() {}
	void domain_shader::init() {}
	void compute_shader::init() {}
	void mesh_shader::init() {}
	void amplification_shader::init() {}

	template<class _shader_type>
	std::shared_ptr<_shader_type> Shader<_shader_type>::load_native(const HAL::shader_header& header, resource_file_depender& depender)
	{

		std::optional<CompiledShader> res_blob;


		while (!res_blob)
		{
			depender.clear();


			if (header.contains_text)
			{
				HAL::shader_include In("shaders/", depender);
				res_blob = ShaderCompiler::get().Compile_Shader(header.file_name, header.macros, compile_code_dxil, header.entry_point, header.flags, &In);
			}
			else
			{
				HAL::shader_include In(header.file_name, depender);
				res_blob = ShaderCompiler::get().Compile_Shader_File(header.file_name, header.macros, compile_code_dxil, header.entry_point,header.flags,  &In);
			}
			// The retry loop exists for editing a broken shader live. With no compiler
			// a failure is permanent, so give back an empty shader instead of spinning.
			if (!res_blob && !ShaderCompiler::can_compile)
			{
				std::string macros;
				for (auto& m : header.macros)
					macros += " " + m.name + "=" + m.value;
				Log::get() << Log::LEVEL_ERROR << "missing precompiled shader cache/" << get_backend_name() << "/" << Hasher::file_name(header)
				           << ".bin: " << header.file_name << " " << header.entry_point << macros << Log::endl;

				auto empty = std::make_shared<_shader_type>();
				empty->header = header;
				return empty;
			}
		}

		auto result = std::make_shared<_shader_type>();
		result->header = header;
		result->blob = std::move(*res_blob);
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

	template std::shared_ptr<pixel_shader> Shader<pixel_shader>::load_native(const shader_header&, resource_file_depender&);
	template std::shared_ptr<vertex_shader> Shader<vertex_shader>::load_native(const shader_header&, resource_file_depender&);
	template std::shared_ptr<geometry_shader> Shader<geometry_shader>::load_native(const shader_header&, resource_file_depender&);
	template std::shared_ptr<domain_shader> Shader<domain_shader>::load_native(const shader_header&, resource_file_depender&);
	template std::shared_ptr<hull_shader> Shader<hull_shader>::load_native(const shader_header&, resource_file_depender&);
	template std::shared_ptr<compute_shader> Shader<compute_shader>::load_native(const shader_header&, resource_file_depender&);
	template std::shared_ptr<library_shader> Shader<library_shader>::load_native(const shader_header&, resource_file_depender&);
	template std::shared_ptr<mesh_shader> Shader<mesh_shader>::load_native(const shader_header&, resource_file_depender&);
	template std::shared_ptr<amplification_shader> Shader<amplification_shader>::load_native(const shader_header&, resource_file_depender&);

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

	FOR_EACH_ARCHIVE(SERIALIZE_INSTANTIATE, Shader<pixel_shader>)
	FOR_EACH_ARCHIVE(SERIALIZE_INSTANTIATE, Shader<vertex_shader>)
	FOR_EACH_ARCHIVE(SERIALIZE_INSTANTIATE, Shader<geometry_shader>)
	FOR_EACH_ARCHIVE(SERIALIZE_INSTANTIATE, Shader<domain_shader>)
	FOR_EACH_ARCHIVE(SERIALIZE_INSTANTIATE, Shader<hull_shader>)
	FOR_EACH_ARCHIVE(SERIALIZE_INSTANTIATE, Shader<compute_shader>)
	FOR_EACH_ARCHIVE(SERIALIZE_INSTANTIATE, Shader<library_shader>)
	FOR_EACH_ARCHIVE(SERIALIZE_INSTANTIATE, Shader<mesh_shader>)
	FOR_EACH_ARCHIVE(SERIALIZE_INSTANTIATE, Shader<amplification_shader>)
}
