module Graphics:Materials.UniversalMaterial;
import RenderSystem;

import :QuantaSplat;
import :TextureStreaming;

import HAL;
import Core;
import Generated.GI.Voxel.PSO;
import Generated.Meshes;
import Generated.Shadows.VSM.PSO;

using namespace HAL;

SERIALIZE_IMPL(Materials::RenderPass)
{
	ar& NVP(ps_shader);
	ar& NVP(ds_shader);
	ar& NVP(hs_shader);

	IF_LOAD()
		init_pipeline_id();
}

SERIALIZE_IMPL(Materials::PipelineSimple)
{
	SAVE_PARENT(Pipeline);
	ar& NVP(pixel);
}

SERIALIZE_IMPL(Materials::PipelinePasses)
{
	SAVE_PARENT(Pipeline);

	{
		PROFILE(L"pso_set_gbuffer");
		ar& NVP(gbuffer);
	}
	{
		PROFILE(L"pso_set_depth_draw");
		ar& NVP(depth_draw);
	}
	{
		PROFILE(L"pso_set_voxelization");
		ar& NVP(voxelization);
	}
	{
		PROFILE(L"pso_set_vsm_depth_draw");
		ar& NVP(vsm_depth_draw);
	}
	{
		PROFILE(L"pso_set_gbuffer_vs");
		ar& NVP(gbuffer_vs);
	}
	ar& NVP(transparency_mode);

	// Loading leaves every variant uncreated.
	IF_LOAD()
	{
		if (eager_variants())
		{
			PROFILE(L"pso_variant_build_all");
			eager = true;
			build_all(gbuffer);
			build_all(depth_draw);
			build_all(voxelization);
			build_all(vsm_depth_draw);
			build_all(gbuffer_vs);
		}
	}
}

REGISTER_TYPE_AS(Materials::PipelinePasses, "materials::PipelinePasses");
CEREAL_REGISTER_POLYMORPHIC_RELATION(Materials::Pipeline, Materials::PipelinePasses);
CEREAL_FORCE_REGISTER(Materials::PipelinePasses);
CEREAL_FORCE_REGISTER_RELATION(Materials::Pipeline, Materials::PipelinePasses);

REGISTER_TYPE_AS(Materials::PipelineSimple, "materials::PipelineSimple");
CEREAL_REGISTER_POLYMORPHIC_RELATION(Materials::Pipeline, Materials::PipelineSimple);
CEREAL_FORCE_REGISTER(Materials::PipelineSimple);
CEREAL_FORCE_REGISTER_RELATION(Materials::Pipeline, Materials::PipelineSimple);

// ---------------------------------------------------------------------------
// PipelinePasses
// ---------------------------------------------------------------------------

Materials::PipelinePasses::PipelinePasses(uint id, std::string pixel, std::string tess, std::string voxel, std::string raytracing, MaterialContext::ptr context, Meshes::TransparencyMode mode) :Pipeline(id), transparency_mode(mode)
{
	// clip() only in Masked PSOs: a discard anywhere in the pixel shader turns
	// off early depth for every draw using it, even when opacity is always 1.
	// DRAW_ID_INPUT: behind a mesh shader (no tessellation), the pixel shader
	// takes the draw id per primitive -- Vulkan's only way to get it there. The
	// tessellation front ends output no such attribute.
	auto with_draw_id = [](std::vector<HAL::ShaderMacro> macros)
	{
		macros.emplace_back("DRAW_ID_INPUT", "1");
		return macros;
	};
	auto pixel_macros = context->get_pixel_result().macros;
	if (mode == Meshes::TransparencyMode::Masked)
		pixel_macros.emplace_back("ALPHA_CLIP", "1");
	auto voxel_macros = context->get_pixel_result().macros;
	if (tess.empty())
	{
		pixel_macros = with_draw_id(pixel_macros);
		voxel_macros = with_draw_id(voxel_macros);
	}

	// Only the main view's draws bind the texture feedback (QuantaFeedback::textures); the depth, voxel and shadow draws
	// run the same pixel shaders without it.
	auto gbuffer_macros = pixel_macros;
	if (TextureStreaming::Manager::supported())
		gbuffer_macros.emplace_back("STREAM_FEEDBACK", "1");

	// Lazy sets resolve every variant's description (and so load or compile its shaders) here, while the
	// lambdas' by-reference captures are alive; only the pipeline objects wait for a draw.
	eager = eager_variants();
	const auto creation = eager ? PSOCreation::Eager : PSOCreation::Lazy;

	depth_draw = std::make_shared<PSOS::Meshes::DepthDraw>(RenderSystem::get().get_device(), creation, [&](SimpleGraphicsPSO& target, PSOS::Meshes::DepthDraw::Keys& )
	{
		target.name += std::to_string(id);
		target.pixel = { pixel, "PS", HAL::ShaderOptions::None, pixel_macros, true };

		if (!tess.empty())
		{
			target.hull = { tess, "HS", HAL::ShaderOptions::None,context->get_tess_result().macros, true };
			target.domain = { tess, "DS", HAL::ShaderOptions::None,context->get_tess_result().macros, true };
			target.topology = HAL::PrimitiveTopologyType::PATCH;
		}
		else
		{
			target.topology = HAL::PrimitiveTopologyType::TRIANGLE;
		}
	});

	gbuffer = std::make_shared<PSOS::Meshes::GBufferDraw>(RenderSystem::get().get_device(), creation, [&](SimpleGraphicsPSO& target, PSOS::Meshes::GBufferDraw::Keys& )
	{
		target.name += std::to_string(id);
		target.pixel = { pixel, "PS", HAL::ShaderOptions::None, gbuffer_macros, true };

		if (!tess.empty())
		{
			target.hull = { tess, "HS", HAL::ShaderOptions::None,context->get_tess_result().macros, true };
			target.domain ={ tess, "DS", HAL::ShaderOptions::None,context->get_tess_result().macros, true };
			target.topology = HAL::PrimitiveTopologyType::PATCH;
		}
		else
		{
			target.topology = HAL::PrimitiveTopologyType::TRIANGLE;
		}
	});

	voxelization = std::make_shared<PSOS::GI::Voxel::Voxelization>(RenderSystem::get().get_device(), creation, [&](SimpleGraphicsPSO& target, PSOS::GI::Voxel::Voxelization::Keys& )
	{
		target.name += std::to_string(id);
		target.pixel = { pixel, "PS_VOXEL", HAL::ShaderOptions::None, voxel_macros, true };

		if (!tess.empty())
		{
			target.hull = { tess, "HS", HAL::ShaderOptions::None,context->get_tess_result().macros, true };
			target.domain = { tess, "DS", HAL::ShaderOptions::None,context->get_tess_result().macros, true };
			target.topology = HAL::PrimitiveTopologyType::PATCH;
		}
		else
		{
			target.topology = HAL::PrimitiveTopologyType::TRIANGLE;
		}
	});

	// Only for alpha-cutout materials -- see vsm_depth_draw's own comment.
	// VSM has no tessellation support (mesh_shader_vsm.hlsl is mesh-shader-
	// only, no HS/DS stage), so unlike depth_draw/gbuffer above this never
	// wires a tess variant even when `tess` is non-empty -- a tessellated
	// cutout material simply keeps its VSM shadow un-displaced, same
	// limitation VSM already has for tessellated opaque materials via the
	// plain VSMDepthDraw PSO.
	if (mode == Meshes::TransparencyMode::Masked)
	{
		vsm_depth_draw = std::make_shared<PSOS::Shadows::VSM::VSMDepthDrawMaterial>(RenderSystem::get().get_device(), creation, [&](SimpleGraphicsPSO& target, PSOS::Shadows::VSM::VSMDepthDrawMaterial::Keys&)
		{
			target.name += std::to_string(id);
			// PS_VSM_DEPTH, not PS -- mesh_shader_vsm.hlsl's vertex output is
			// much smaller than mesh_shader.hlsl's (no normal/tangent/
			// binormal/motion data), so this can't reuse the same PS entry
			// depth_draw/gbuffer above do. See PS_VSM_DEPTH's own comment in
			// UniversalMaterial.hlsl.
			target.pixel = { pixel, "PS_VSM_DEPTH", HAL::ShaderOptions::None, with_draw_id(context->get_pixel_result().macros), true };
			target.topology = HAL::PrimitiveTopologyType::TRIANGLE;
		});
	}

	// Not with tessellation: its front end is hull/domain shaders, and a vertex stage is no replacement.
	if (tess.empty() && (!RenderSystem::get().get_device().is_mesh_shader_supported() || PipelineOptions::vertex_front_end()))
	{
		auto vertex_macros = gbuffer_macros;
		vertex_macros.emplace_back("VERTEX_FRONT_END", "1");   // draw id as a flat input (draw_data.hlsl)

		gbuffer_vs = std::make_shared<PSOS::Meshes::GBufferDrawVS>(RenderSystem::get().get_device(), creation, [&](SimpleGraphicsPSO& target, PSOS::Meshes::GBufferDrawVS::Keys&)
		{
			target.name += std::to_string(id);
			target.pixel = { pixel, "PS", HAL::ShaderOptions::None, vertex_macros, true };
			target.topology = HAL::PrimitiveTopologyType::TRIANGLE;
		});
	}

	if (RenderSystem::get().get_device().is_rtx_supported())
		raytrace_lib = HAL::LibraryShader::get_resource({ raytracing, "" , HAL::ShaderOptions::None, context->hit_shader.macros, true });
}

namespace
{
	VariableContext& pso_variant_context()
	{
		static auto ctx = VariableContext::create(L"PSO variants");
		return *ctx;
	}

	Variable<bool> eager_pso_variants = { false, "Eager PSO variants", &pso_variant_context() };
}

bool Materials::PipelinePasses::eager_variants()
{
	// Tools save every variant's shaders after waiting for is_built(), and tests compare frames that assume every
	// variant exists: both keep the old behaviour.
	return eager_pso_variants || Application::test_mode;
}

void Materials::PipelinePasses::warm_variants() const
{
	PROFILE(L"pso_variant_warm");
	gbuffer->psos.warm(true);
	depth_draw->psos.warm(true);
	// All of them (two and one): their passes cache what they draw (static voxels, shadow pages), so a first
	// draw that finds them missing is costly to make up.
	voxelization->psos.all_settled();
	if (vsm_depth_draw)
		vsm_depth_draw->psos.all_settled();
	if (gbuffer_vs)
		gbuffer_vs->psos.warm(true);
}

bool Materials::PipelinePasses::is_built() const
{
	auto ready = [this](const auto& set)
	{
		if (!set)
			return true;
		return eager ? set->psos.all_settled() : set->psos.warm(true);
	};

	// Not short-circuited: each call also starts what its set is missing.
	const bool g = ready(gbuffer);
	const bool d = ready(depth_draw);
	const bool v = ready(gbuffer_vs);
	return g && d && v;
}

void Materials::PipelinePasses::set_vertex_front_end(HAL::GraphicsContext& graphics)
{
	bind_vertex_front_end(graphics);
}

bool Materials::PipelinePasses::bind_vertex_front_end(HAL::GraphicsContext& graphics)
{
	auto pso = gbuffer_vs ? gbuffer_vs->get_pso() : nullptr;
	if (!pso || !pso->is_built())
		return false;
	graphics.set_pipeline(pso);
	return true;
}

void Materials::PipelinePasses::set(RenderType render_type, MeshType type, HAL::GraphicsContext& graphics, bool hiz_occlusion, bool capture_meshlets, bool cluster_lod)
{
	bind(render_type, type, graphics, hiz_occlusion, capture_meshlets, cluster_lod);
}

PSOSkipRecord& Materials::PipelinePasses::skip_record(RenderType render_type, MeshType type)
{
	static PSOSkipRecord records[3][8];
	return records[(int)render_type][(int)type & 7];
}

bool Materials::PipelinePasses::bind(RenderType render_type, MeshType type, HAL::GraphicsContext& graphics, bool hiz_occlusion, bool capture_meshlets, bool cluster_lod)
{
	const auto seen = PSOSkipRecord::now();
	HAL::PipelineState::ptr pso;
	if (render_type == RenderType::Depth)
	{
		// Must agree with MeshRenderer::render_meshes (only a context with a LOD threshold walks the clusters).
		const bool quanta = cluster_lod && Quanta::draw_enabled();
		pso = depth_draw->get_pso(
			PSOS::Meshes::DepthDraw::HiZOcclusion.use(hiz_occlusion) |
			PSOS::Meshes::DepthDraw::ClusterLod.use(cluster_lod) |
			PSOS::Meshes::DepthDraw::Quanta.use(quanta));
	}
	else
		if (render_type == RenderType::Pixel)
		{
			// Must agree with MeshRenderer::render_meshes, whose gather hands out the matching arguments.
			const bool quanta = cluster_lod && Quanta::draw_enabled();
			pso = gbuffer->get_pso(
				PSOS::Meshes::GBufferDraw::HiZOcclusion.use(hiz_occlusion) |
				PSOS::Meshes::GBufferDraw::CaptureMeshlets.use(capture_meshlets) |
				PSOS::Meshes::GBufferDraw::ClusterLod.use(cluster_lod) |
				PSOS::Meshes::GBufferDraw::Quanta.use(quanta));
		}
		else
		{
			pso = voxelization->get_pso(PSOS::GI::Voxel::Voxelization::Dynamic.use(type == MeshType::Dynamic));
		}

	if (!pso || !pso->is_built())
	{
		skip_record(render_type, type).skipped(seen);
		return false;
	}
	graphics.set_pipeline(pso);
	return true;
}

// ---------------------------------------------------------------------------
// PipelineManager
// ---------------------------------------------------------------------------

Materials::Pipeline::ptr Materials::PipelineManager::get_pipeline(Pipeline::ptr orig)
{
	Pipeline::ptr result;
	{
		std::lock_guard<std::mutex> g(m);

		auto& pip = pipelines[orig->hash];
		if (!pip)
		{
			// Same numbering as the pipelines made in this run, below.
			orig->set_id((uint)pipelines.size());
			pip = orig;
		}

		result = pip;
	}

	// Not warmed here: this is a pipeline as saved, and its shader text may have been generated from headers that
	// changed since. UniversalMaterial::load_partitions() warms it once it knows the material is current; a stale
	// one is replaced by the first update() and must not be compiled against today's includes.
	return result;
}

Materials::Pipeline::ptr Materials::PipelineManager::get_pipeline(std::string pixel, std::string tess, std::string voxel, std::string raytracing, MaterialContext::ptr context, Meshes::TransparencyMode mode)
{
	std::shared_ptr<PipelinePasses> created;
	Pipeline::ptr result;
	{
		std::lock_guard<std::mutex> g(m);
		// The mode is part of the key: the GPU gather routes draws per pipeline,
		// so two materials with identical shader text but different modes must
		// not share one.
		auto hash = crc32(pixel + tess + std::to_string((uint)mode));
		auto&& pip = pipelines[hash];

		if (!pip)
		{
			try
			{
				created = std::make_shared<PipelinePasses>((uint)pipelines.size(), pixel,tess,voxel,raytracing,context,mode);
			}
			catch (...)
			{
				// A shader does not compile. The empty entry would make the next pipeline's id one too high.
				pipelines.erase(hash);
				throw;
			}
			created->hash = hash;
			pip = created;
		}

		result = pip;
	}

	if (created)
		created->warm_variants();

	return result;
}

Materials::PipelineSimple::PipelineSimple(uint id, PixelShader::ptr pixel) : Pipeline(id)
{
}

void Materials::PipelineSimple::set(RenderType render_type, MeshType type, HAL::GraphicsContext& graphics, bool hiz_occlusion, bool capture_meshlets, bool cluster_lod)
{
}
