module Graphics:Materials.UniversalMaterial;
import RenderSystem;

import :EngineAssets;
import :TextureStreaming;
import :RTX;

import HAL;
import Core;
import Generated.Editor;
import Generated.Meshes.Common;

using namespace HAL;

void removeme() // TODO: VS issue - make dummy unused func to compile entire cpp =[
{
	auto res = serializer::deserialize<std::string>("");
}

SERIALIZE_IMPL(Materials::UniversalMaterial::BuildInfo)
{
	ar& NVP(ps_header_hash);
	ar& NVP(rt_header_hash);
}

SERIALIZE_IMPL(Materials::UniversalMaterial)
{
	// A save runs on another thread than generate_material(), which replaces most of what is written here.
	std::unique_lock<std::mutex> generated(generated_mutex, std::defer_lock);
	if constexpr (Archive::is_saving::value)
		generated.lock();

	SAVE_PARENT(MaterialAsset);
	{
		PROFILE(L"material_ser_textures");
		ar& NVP(textures);
		ar& NVP(texture_to_linear);
	}

	// Editing data (the graph and the shader-include assets it is generated from) only goes into
	// Editor files; a Device file is the same material without it (see AssetTarget).
	bool editor_data = AssetSerialization::target() == AssetTarget::Editor;
	ar& NVP(editor_data);
	if (editor_data)
	{
		PROFILE(L"material_ser_editor_data");
		ar& NVP(graph);
		ar& NVP(include_file);
		ar& NVP(include_file_raytacing);
	}

	{
		PROFILE(L"material_ser_uniforms");
		ar& NVP(ps_uniforms);
		ar& NVP(tess_uniforms);
		ar& NVP(transparency_mode);
		ar& NVP(opacity_texture_slot);
	}
	{
		PROFILE(L"material_ser_pipeline");
		ar& NVP(pipeline);
	}

	{
		PROFILE(L"material_ser_raytracing_lib");
		ar& NVP(raytracing_lib);
	}

	IF_LOAD()
	{
		{
			PROFILE(L"material_load_pipeline_resolve");
			auto new_pip = PipelineManager::get().get_pipeline(pipeline);

			pipeline = nullptr;
			pipeline = new_pip;
		}

		compile();
	}
}

REGISTER_TYPE_AS(Materials::UniversalMaterial, "materials::universal_material");
CEREAL_REGISTER_POLYMORPHIC_RELATION(MaterialAsset, Materials::UniversalMaterial);
CEREAL_REGISTER_DYNAMIC_INIT(UniversalMaterial);
CEREAL_FORCE_REGISTER(Materials::UniversalMaterial);
// Register Asset→MaterialAsset first so the BFS in PolymorphicVirtualCaster
// can immediately build the transitive path Asset→UniversalMaterial.
CEREAL_FORCE_REGISTER_RELATION(Asset, MaterialAsset);
CEREAL_FORCE_REGISTER_RELATION(MaterialAsset, Materials::UniversalMaterial);

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

DynamicData generate_data(std::vector<Uniform::ptr>& un)
{
	DynamicData data;

	int offset = 0;

	for (auto& u : un)
	{
		int need_size = u->type.get_size();

		while (offset > 0 && (offset + need_size) > 16)
		{
			data.emplace_back(std::byte(0));
			offset = (offset + 1) % 16;
		}

		std::byte* ptr = nullptr;

		if (u->type == types::float1)
		{
			ptr = reinterpret_cast<std::byte*>(&u->value.f_value);
		}

		if (u->type == types::float2)
		{
			ptr = reinterpret_cast<std::byte*>(&u->value.f2_value);
		}

		if (u->type == types::float3)
		{
			ptr = reinterpret_cast<std::byte*>(&u->value.f3_value);
		}

		if (u->type == types::float4)
		{
			ptr = reinterpret_cast<std::byte*>(&u->value.f4_value);
		}

		data.insert(data.end(), ptr, ptr + need_size);

		offset = (offset + need_size) % 16;
	}

	// Mirrors MaterialContext::generate_uniform_struct()'s own fallback: an
	// empty uniform list still gets "struct MaterialCB { int dummy; };" on
	// the HLSL side (a material with only textures, no scalar/vector params,
	// is a real, common case), so the CPU-side buffer can never be truly
	// empty either -- a 0-byte dynamic CBV against a 4-byte-expecting shader
	// struct was corrupting the whole MaterialInfo binding (textures
	// included), not just leaving an unused dummy field, making
	// texture-only materials render black.
	if (data.empty())
		data.resize(sizeof(int));

	return data;
}

// ---------------------------------------------------------------------------
// UniversalMaterial — heavy rendering logic
// ---------------------------------------------------------------------------

namespace
{
	// FNV-1a 64: saved in files, so it must give the same value in every run and build (std::hash does not promise that).
	uint64_t header_content_hash(const std::string& text)
	{
		uint64_t hash = 14695981039346656037ull;
		for (unsigned char c : text)
		{
			hash ^= c;
			hash *= 1099511628211ull;
		}
		return hash;
	}
}

void Materials::UniversalMaterial::save_partitions(FileDataStorage& storage)
{
	if (!ps_header_hash && !rt_header_hash)
		return;

	BuildInfo info;
	info.ps_header_hash = ps_header_hash;
	info.rt_header_hash = rt_header_hash;
	storage.put("material_build", info);
}

void Materials::UniversalMaterial::load_partitions(FileDataStorage& storage, universal_context* context)
{
	// A device file has no graph or headers to regenerate from: its pipeline stands as saved.
	const bool can_regenerate = graph.get() && include_file && include_file_raytacing;

	BuildInfo info;
	bool has_info = storage.has("material_build");
	if (has_info)
	{
		try
		{
			storage.get("material_build", info, context);
		}
		catch (const std::exception& e)
		{
			Log::get() << "material build info not loaded: " << e.what() << Log::endl;
			has_info = false;
		}
	}

	if (has_info)
	{
		ps_header_hash = info.ps_header_hash;
		rt_header_hash = info.rt_header_hash;
	}

	// The pipeline in the file was generated from the header texts these hashes are of. Only where both headers are
	// still those is the material current. Asked for explicitly: the header versions cannot tell, a freshly loaded
	// header is at version 0 like a material that was never generated against it.
	const bool current = has_info
		&& info.ps_header_hash == header_content_hash(include_file ? include_file->get_data() : std::string())
		&& info.rt_header_hash == header_content_hash(include_file_raytacing ? include_file_raytacing->get_data() : std::string());

	if (include_file)
		ps_header_version = include_file->get_version();
	if (include_file_raytacing)
		rt_header_version = include_file_raytacing->get_version();

	if (can_regenerate && !current)
		need_regenerate_material = true;
	else if (auto passes = std::dynamic_pointer_cast<PipelinePasses>(pipeline))
		passes->warm_variants();
}

void Materials::UniversalMaterial::update()
{
	PROFILE(L"universal_material");

	// Catch header reloads that happened before this material existed (or whose
	// change notification we missed): the shared BinaryAsset's version will be
	// ahead of what we last generated against.
	if ((include_file          && include_file->get_version()          != ps_header_version) ||
		(include_file_raytacing && include_file_raytacing->get_version() != rt_header_version))
		need_regenerate_material = true;

	if (failed_files_version && *failed_files_version != RenderSystem::get().get_device().get_pipeline_reload().get_files_version())
		need_regenerate_material = true;

	if (need_regenerate_material)
	{
		PROFILE(L"material_generate");
		const bool generated = generate_material();
		need_regenerate_material = false;

		// A regenerated pipeline and its header hashes are not what is on disk: flagged, so the Asset Explorer's SAVE
		// writes them (a file saved before the hashes existed regenerates on every load until it is saved again).
		if (generated)
			mark_changed();
	}

	if (need_update_uniforms)
	{
		PROFILE(L"material_update_uniforms");
		auto generate = [this](std::vector<Uniform::ptr>& un)
		{
			pixel_data = generate_data(un);
			if (pixel_data.empty())
				return;
		};

		generate(ps_uniforms);

		need_update_compiled = true;
	}

	if (need_update_compiled)
	{
		PROFILE(L"material_update_compiled");
		material_info.GetStream_info() = TextureStreaming::Manager::get().stream_info.structured_buffer;
		material_info.GetTextures() = texture_srvs;// textures_handle ? (uint)textures_handle.get_offset() : 0;
		material_info.GetData() = pixel_data;
		compiled_material_info = material_info.compile(RenderSystem::get().get_device().get_static_gpu_data());
		local_addr = compiled_material_info.compiled().get_offset();

		{
			auto elem = info_handle.map();// UniversalMaterialInfoPartManager::get().map_elements(info_handle.get_offset(), 1);
			elem[0].pipeline_id = pipeline->get_id();
			elem[0].material_cb = compiled_material_info.compiled().get_offset();
			elem[0].transparency_mode = transparency_mode;

			info_handle.write(0, elem);
		}

		{
			PROFILE(L"material_update_rtx");
			update_rtx();
		}

		// pixel_data just changed (e.g. a slider drag) -- let any attached
		// MaterialPreviewSession know its cached preview PSO/dispatch is stale.
		preview_generation++;
	}

	if (need_update_uniforms || need_update_compiled)
	{
		PROFILE(L"material_mark_contents_changed");
		mark_contents_changed();
	}

	need_update_uniforms = false;
	need_update_compiled = false;
}

// Phase 5.19 (RTX blocker search): finds which texture (if any) directly
// drives the material graph's opacity output, so VSM's inline RayQuery
// candidate loop can sample it later without needing the material's
// compiled shader (inline ray tracing has no local root signature to reach
// per-material shader code with -- see VSM_ShadowResolve.hlsl's own
// comment). Deliberately narrow: only recognizes the single common shape
// AssimpLoader's own opacity import produces (get_opacity() <- a
// SamplingNode's output <- a TextureAssetNode) -- a one-hop-then-one-hop
// walk, not a general graph evaluator. Anything else (opacity computed by
// a value node, combined from multiple textures, driven by a chain of
// intermediate math nodes) returns nullptr, and the caller leaves
// opacity_texture_index at its "unknown" sentinel -- that material's
// candidate hits are then always committed by the verify ray (today's
// behavior, not a regression, just not improved yet for that case).
static TextureSRVParams::ptr find_opacity_texture(MaterialGraph* graph)
{
	auto opacity = graph->get_opacity();
	if (!opacity || opacity->input_connections.empty())
		return nullptr;

	auto src = (*opacity->input_connections.begin())->from;
	auto sampling = src ? dynamic_cast<SamplingNode*>(src->owner) : nullptr;
	if (!sampling)
		return nullptr;

	auto tex_input = sampling->get_texture_input();
	if (!tex_input || tex_input->input_connections.empty())
		return nullptr;

	auto tex_src = (*tex_input->input_connections.begin())->from;
	auto tex_node = tex_src ? dynamic_cast<TextureAssetNode*>(tex_src->owner) : nullptr;
	if (!tex_node)
		return nullptr;

	return tex_node->get_texture_info();
}

void Materials::UniversalMaterial::compile()
{
	PROFILE(L"material_compile");
	start_changing_contents();

	// Also the load path: generate_material() doesn't run for a deserialized material.
	{
		PROFILE(L"material_compile_resolve_transparency");
		resolve_transparency_mode();
	}

	handlers.clear();

	texture_srvs.resize(textures.size());

	{
		PROFILE(L"material_compile_textures");
		for (int i = 0; i < textures.size(); i++)
		{
			TextureAsset::ptr tex = *textures[i];
			bool has_texture;
			{
				PROFILE(L"material_compile_get_texture");
				has_texture = tex && tex->has_texture_2d();
			}
			if (has_texture)
			{
				PROFILE(L"material_compile_render_texture");
				auto render_texture = tex->get_render_texture();
				// texture_to_linear may be shorter than textures for a material
				// serialized before this field existed -- default to false (the
				// plain linear view) rather than indexing out of bounds.
				bool to_linear = i < (int)texture_to_linear.size() && texture_to_linear[i];
				texture_srvs[i] = to_linear ? render_texture->texture_2d_srgb().texture_2d : render_texture->texture_2d().texture_2d;
				TextureStreaming::Manager::get().bind_view(render_texture->resource.get(), texture_srvs[i].get_offset());
			}

			else
				texture_srvs[i] = EngineAssets::missing_texture.get_asset()->get_texture()->texture_2d().texture_2d;
		}
	}

	auto generate = [this](std::vector<Uniform::ptr>& un)
	{
		pixel_data = generate_data(un);

		for (auto u : un)
		{
			handlers.emplace_back();
			u->on_change.register_handler(&handlers.back(), [this](Uniform* u)
				{
					need_update_uniforms = true;
				});
		}
	};

	generate(ps_uniforms);
	material_info.GetStream_info() = TextureStreaming::Manager::get().stream_info.structured_buffer;
	material_info.GetTextures() = texture_srvs;// textures_handle ? (uint)textures_handle.get_offset() : 0;
	material_info.GetData() = pixel_data;
	{
		PROFILE(L"material_compile_info");
		compiled_material_info = material_info.compile(RenderSystem::get().get_device().get_static_gpu_data());
	}

	local_addr = compiled_material_info.compiled().get_offset();

	if (!info_handle)
	{
		info_handle = UniversalMaterialInfoPartManager::get().allocate(1);
	}

	auto elem = info_handle.map();
	elem[0].pipeline_id = pipeline->get_id();
	elem[0].material_cb = compiled_material_info.compiled().get_offset();
	elem[0].transparency_mode = transparency_mode;

	// ~0u ("unknown") unless find_opacity_texture() recognizes a simple
	// direct texture->opacity wiring -- see its own comment. Stored as the
	// RAW bindless descriptor-heap index of that one texture (texture_srvs[
	// idx].get_offset(), same accessor material_cb itself uses above) --
	// deliberately NOT an index into MaterialInfo.textures[]: that array
	// lives inline after MaterialInfo's own [dynamic] MaterialCB data,
	// whose byte size varies per material's own uniform payload, so its
	// real offset isn't knowable without the per-material compiled shader
	// (see VSM_ShadowResolve.hlsl's own comment on why that's unavailable
	// to an inline RayQuery). Reading straight from texture_srvs sidesteps
	// that entirely -- ResourceDescriptorHeap[opacity_texture_index] is a
	// plain Texture2D, unconditionally, from anywhere.
	elem[0].opacity_texture_index = ~0u;
	// The slot is worked out from the graph when there is one and stored with the material; a device build
	// has no graph and uses the stored slot.
	if (graph.get() && context && transparency_mode == Meshes::TransparencyMode::Masked)
	{
		opacity_texture_slot = -1;
		if (auto opacity_tex = find_opacity_texture(graph.get().get()))
		{
			auto srv_list = context->get_textures();
			auto it = std::find(srv_list.begin(), srv_list.end(), opacity_tex);
			if (it != srv_list.end())
				opacity_texture_slot = (int)(it - srv_list.begin());
		}
	}
	if (opacity_texture_slot >= 0 && (size_t)opacity_texture_slot < texture_srvs.size())
		elem[0].opacity_texture_index = texture_srvs[opacity_texture_slot].get_offset();

	info_handle.write(0, elem);

	need_update_compiled = false;
	need_update_uniforms = false;

	if (RenderSystem::get().get_device().is_rtx_supported())
	{
		PROFILE(L"material_compile_rtx_init");
		RTX::get().rtx.init_material(this);
	}
	// Quiet: compile() also runs when a material is deserialized, and a load is not a change. An edit goes through
	// generate_material(), which announces it once after this returns.
	end_changing_contents(false);
}

void Materials::UniversalMaterial::generate_texture_handles()
{
}

// Opacity wired with its threshold wired to a constant 0 means a blended surface
// (partial coverage, drawn as a thin translucent layer); any other threshold, or
// none, is a cutout.
static bool opacity_is_blended(MaterialGraph* g)
{
	if (!g || !g->get_opacity()->has_input())
		return false;

	auto threshold = g->get_opacity_threshold();

	if (threshold->input_connections.empty())
		return false;

	auto* constant = dynamic_cast<ScalarNode*>((*threshold->input_connections.begin())->from->owner);
	return constant && constant->get_value() <= 0.0f;
}

// IOR or transmission weight wired, or a blended opacity -> Translucent; else
// opacity wired -> Masked; else Opaque.
void Materials::UniversalMaterial::resolve_transparency_mode()
{
	auto g = graph.get();
	if (!g)
		return;   // a device build has no graph: the mode and blend flag stored with the material stand

	opacity_blend = opacity_is_blended(g.get());

	if (opacity_blend || g->get_ior()->has_input() || g->get_transmission_weight()->has_input())
		transparency_mode = Meshes::TransparencyMode::Translucent;
	else if (g->get_opacity()->has_input())
		transparency_mode = Meshes::TransparencyMode::Masked;
	else
		transparency_mode = Meshes::TransparencyMode::Opaque;
}

bool Materials::UniversalMaterial::generate_material()
{
	std::unique_lock<std::mutex> generated(generated_mutex);

	// Everything new stays in locals until all shaders have compiled.
	MaterialContext::ptr context(new MaterialContext);
	const auto old_transparency_mode = transparency_mode;
	const bool old_opacity_blend = opacity_blend;

	if (!info_handle)
	{
		info_handle = UniversalMaterialInfoPartManager::get().allocate(1);
	}

	context->start(include_file->get_data(), graph.get().get());

	// Masked: any-hit alpha test + tinting ColorShadowPass closest-hit.
	// Translucent: TranslucentPass closest-hit, transmission-tinted shadows.
	resolve_transparency_mode();
	if (transparency_mode == Meshes::TransparencyMode::Masked)
		context->hit_shader.macros.emplace_back("TRANSPARENT", "1");
	else if (transparency_mode == Meshes::TransparencyMode::Translucent)
		context->hit_shader.macros.emplace_back("TRANSLUCENT", "1");

	if (opacity_blend)
		context->hit_shader.macros.emplace_back("TRANSLUCENT_BLEND", "1");

	// The hit shaders read MaterialInfo through the hit group's local data,
	// which Vulkan delivers as the shader record (see Prism's slot template).
	// Vulkan-only so D3D12's library cache keys stay as they were.
	if (HAL::get_backend_name() == "vulkan")
		context->hit_shader.macros.emplace_back("HAL_SHADER_RECORD_MaterialInfo", "1");

	auto ps_str = context->get_pixel_result().uniforms + include_file->get_data() + context->get_pixel_result().text;
	auto tess_orig_shader = context->get_tess_result().text;
	auto tess_str = tess_orig_shader.empty() ? std::string() : (context->get_tess_result().uniforms + include_file->get_data() + tess_orig_shader);
	auto voxel_str = context->get_voxel_result().uniforms + include_file->get_data() + context->get_voxel_result().text;

	auto raytracing_str = context->hit_shader.uniforms + include_file_raytacing->get_data() + context->hit_shader.text;

	const auto files_version = RenderSystem::get().get_device().get_pipeline_reload().get_files_version();
	if (include_file)
		ps_header_version = include_file->get_version();
	if (include_file_raytacing)
		rt_header_version = include_file_raytacing->get_version();

	try
	{
		std::optional<ShaderErrorsThrow> keep_old;
		if (pipeline)
			keep_old.emplace();

		HAL::LibraryShader::ptr new_lib = HAL::LibraryShader::get_resource({ raytracing_str, "" , ShaderOptions::None, context->hit_shader.macros, true });
		pipeline = PipelineManager::get().get_pipeline(ps_str, tess_str, voxel_str, raytracing_str, context, transparency_mode);
		raytracing_lib = new_lib;
	}
	catch (const std::exception& e)
	{
		if (!pipeline)
			throw;

		Log::get() << Log::level_warning << "material " << get_name() << " stays as it was: " << e.what() << Log::endl;
		transparency_mode = old_transparency_mode;
		opacity_blend = old_opacity_blend;
		failed_files_version = files_version;
		need_regenerate_material = false;
		return false;
	}

	this->context = context;
	failed_files_version.reset();
	++UniversalMaterial::pipeline_epoch;
	ps_uniforms = context->uniforms_ps;

	// Remember which header revisions this generation baked in.
	if (include_file)
	{
		ps_header_hash = header_content_hash(include_file->get_data());
	}
	if (include_file_raytacing)
	{
		rt_header_hash = header_content_hash(include_file_raytacing->get_data());
	}

	{
		textures.clear();
		texture_to_linear.clear();
		for(auto &t:context->get_textures())
		{
			textures.emplace_back(register_asset(t->asset->get_ptr<TextureAsset>()));
			texture_to_linear.push_back(t->to_linear);
		}

		compile();
		preview_source_generation++;
		preview_generation++;
	}

	generated.unlock();

	mark_contents_changed();

	need_regenerate_material = false;

	on_change();
	return true;
}

Materials::UniversalMaterial::UniversalMaterial(MaterialGraph::ptr graph) : include_file(this), include_file_raytacing(this)
{
	include_file = EngineAssets::material_header.get_asset();
	include_file_raytacing = EngineAssets::material_raytracing_header.get_asset();
	this->graph = binary_data<MaterialGraph>(graph);
	graph->add_listener(this, false);
	graph->preview_material = this; // let the graph-output node build a live preview
	need_regenerate_material = true;
	need_update_uniforms = true;
	generate_material();
}

Materials::UniversalMaterial::~UniversalMaterial()
{
	// At shutdown RTX can be gone already, and with it every pointer RTXPSO held to this material.
	if (RTX::is_good())
		RTX::get().rtx.remove_material(this);
}

void Materials::UniversalMaterial::update_rtx()
{
	if (!RenderSystem::get().get_device().is_rtx_supported()) return;
	RTX::get().rtx.update_material(this);
}

size_t Materials::RenderPass::get_pipeline_id()
{
	return pipeline_id;
}

void Materials::RenderPass::init_pipeline_id()
{
	pipeline_id = 2166136261U;
	pipeline_id = hash_iterate(ps_shader ? ps_shader->id : 0, pipeline_id);
	pipeline_id = hash_iterate(ds_shader ? ds_shader->id : 0, pipeline_id);
	pipeline_id = hash_iterate(hs_shader ? hs_shader->id : 0, pipeline_id);
}

uint Materials::UniversalMaterial::get_material_id()
{
	return (uint)info_handle.get_offset();
}

std::atomic<uint64_t> Materials::UniversalMaterial::pipeline_epoch{ 1 };

Materials::Pipeline::ptr Materials::UniversalMaterial::get_pipeline()
{
	return pipeline;
}

int Materials::UniversalMaterial::get_preview_slot(::FlowGraph::Node* node)
{
	return context ? context->get_preview_slot(node) : -1;
}

int Materials::UniversalMaterial::get_preview_slot_count()
{
	return context ? context->get_preview_slot_count() : 0;
}

ShaderSource Materials::UniversalMaterial::get_preview_shader_source()
{
	return context ? context->get_preview_result() : ShaderSource();
}

ShaderSource Materials::UniversalMaterial::get_pixel_shader_source()
{
	return context ? context->get_pixel_result() : ShaderSource();
}

void Materials::UniversalMaterial::render_preview(HAL::ComputeContext& compute, PSOS::Editor::MaterialPreview::ptr preview_pso, HLSL::RWTexture2DArray<float4> results, ivec2 res)
{
	if (!preview_pso)
		return;

	compute.set_pipeline(preview_pso->get_pso());

	Slots::Editor::MaterialPreviewInfo data;
	data.GetTextures() = texture_srvs;
	data.GetData()     = pixel_data;
	data.GetResults()  = results;
	compute.set(data);

	compute.dispatch(res, ivec2(8, 8));
}

void Materials::UniversalMaterial::render_preview_3d(HAL::GraphicsContext& graphics, PSOS::Editor::MaterialPreview3D::ptr preview_pso, HLSL::RWTexture2DArray<float4> results)
{
	if (!preview_pso)
		return;

	graphics.set_pipeline(preview_pso->get_pso());

	Slots::Editor::MaterialPreviewInfo data;
	data.GetTextures() = texture_srvs;
	data.GetData()     = pixel_data;
	data.GetResults()  = results;
	graphics.set(data);
}

Slots::Meshes::MaterialInfo& Materials::UniversalMaterial::get_render_info()
{
	return material_info;
}

void Materials::UniversalMaterial::set(MeshType type, MeshRenderContext::ptr&)
{
}

void Materials::UniversalMaterial::set(RenderType render_type, MeshType type, HAL::GraphicsContext& graphics, bool hiz_occlusion)
{
}
