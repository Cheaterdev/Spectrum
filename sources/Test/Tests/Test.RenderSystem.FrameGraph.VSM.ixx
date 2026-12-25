module;

// FrameGraph.Base.ixx includes this in the global module, outside its export,
// so importing FrameGraph doesn't make ResourceID nameable. Including it here
// in the purview instead would attach a second, distinct ResourceID to this
// module (link errors on every API taking one).
#include "RenderSystem/FrameGraph/autogen/resource_ids.h"

export module Test.RenderSystem.FrameGraph.VSM;

#define TEST_MODULE_ID RSFGVSM

export import Test.Framework;
export import Test.HAL.TextureUtils;

import Core;
import HAL;
import RenderSystem;
import Graphics;
import FrameGraph;

// The shadow passes. The category's setup is in Test.RenderSystem.FrameGraph.ixx.

#include "Test.RenderSystem.FrameGraph.Helpers.h"

export namespace Test
{
	// VSM_Unshadowed (the path without sparse depth: VSMSelectors::supported
	// false) on async compute over a synthetic GBuffer, 16 frames. Faulted the
	// device on NVIDIA Vulkan with sparse depth off (VK_ERROR_DEVICE_LOST,
	// WRITE_INVALID) within the first frames that run scene passes. Checked:
	// no device loss, every pixel against the shader's formula on the CPU, and
	// a D3D12 golden.
	TEST(RenderSystem.FrameGraph, Effect_VSM_Unshadowed_MultiFrame)
	{
		constexpr int w = kReferenceWidth, h = kReferenceHeight;
		const vec3 sun = vec3(0.3f, 0.8f, 0.5f).normalize();
		const SyntheticGBuffer gbuffer(w, h);

		auto sink = make_sink(w, h, 1, 1, HAL::Format::R16G16B16A16_FLOAT);

		FGT_VSMUnshadowedPipeline p;
		VSM vsm(p);
		p.fGT_ProduceGBuffer.render_func   = [&](auto& data, FrameContext& ctx) { gbuffer.upload(data, ctx); };
		p.fGT_CopyResultToSink.render_func = [](auto& data, FrameContext& ctx)
		{
			ctx.get_list()->get_copy().copy_texture(data.FGT_Sink.info->resource, 0, data.ResultTexture.info->resource, 0);
		};

		GraphRunner r;
		r.graph.get_context<Table::Shadows::VSM::VSMSelectors>().supported = false;
		r.graph.get_context<ViewportInfo>().frame_size   = { w, h };
		r.graph.get_context<ViewportInfo>().upscale_size = { w, h };
		r.graph.get_context<SkyInfo>().sun_dir = sun;
		// A defined camera: metallic pixels' sun highlight depends on the view vector, and
		// an unset one leaves it to whatever the constant buffer held (Debug zero-fills
		// it with 0xCC, Profile does not), so the golden would differ between builds.
		Camera cam;
		cam.position = vec3(0.0f, 5.0f, -10.0f);
		cam.target   = vec3(0.0f, 0.0f, 0.0f);
		cam.set_projection_params(math::pi / 4, kReferenceAspect, 0.1f, 1000.0f);
		cam.update();
		r.on_frame = [&](Graph& g)
		{
			g.add_slot_generator([&](Graph& g)
			{
				Slots::Frame::FrameInfo fi;
				fi.GetSunDir().xyz     = g.get_context<SkyInfo>().sun_dir;
				fi.GetCamera()         = cam.camera_cb.current;
				fi.GetPrevCamera()     = cam.camera_cb.current;
				fi.GetBrdf()           = EngineAssets::brdf.get_asset()->get_texture()->texture_3d().texture_3d;
				fi.GetBestFitNormals() = EngineAssets::best_fit_normals.get_asset()->get_texture()->texture_2d().texture_2d;
				g.register_slot_setter(fi.compile(*g.builder.current_frame));
			});
		};
		r.run_frames(p, sink, ivec2(w, h));

		auto result = read_sink(sink.get());
		auto& mip = result->array[0]->mips[0];
		for (int y = 0; y < h; ++y)
			for (int x = 0; x < w; ++x)
			{
				auto px = reinterpret_cast<const uint16_t*>(mip->data.data() + (size_t)y * mip->width_stride) + x * 4;
				const vec3 want = gbuffer.unshadowed(x, y, sun);
				const float got[3] = { half_to_float_normal(px[0]), half_to_float_normal(px[1]), half_to_float_normal(px[2]) };
				const float exp[3] = { want.x, want.y, want.z };
				for (int c = 0; c < 3; ++c)
					if (gbuffer.metallic(x, y) ? got[c] < exp[c] - (2e-3f + 2e-3f * exp[c])
											  : std::abs(got[c] - exp[c]) > 2e-3f + 2e-3f * exp[c])
						throw Test::TestFailure("pixel (" + std::to_string(x) + "," + std::to_string(y) + ") channel "
							+ std::to_string(c) + " is " + std::to_string(got[c]) + ", expected " + std::to_string(exp[c]));
			}

		// A pixel or two on a lobe edge land either side of a rounding step between
		// Debug and optimised builds.
		Test::check_texture_data_reference(result, "fg_vsm_unshadowed", { .max_mismatch_fraction = 0.0001 });
	}

	// NRD_ShadowCombine (the RTX-reference shadow source) with a fully lit shadow
	// must light every pixel exactly as VSM_Unshadowed does: both end in the same
	// diffuse term plus coat attenuation and material_sun_lobes. The material bands
	// cover coat, sheen, anisotropy and a half-metallic standard surface, so a
	// source that drops the lobes (as this one once did) differs from the other.
	TEST(RenderSystem.FrameGraph, Effect_NRDShadowCombine_MatchesVSMLighting)
	{
		constexpr int w = kReferenceWidth, h = kReferenceHeight;
		const vec3 sun = vec3(0.3f, 0.8f, 0.5f).normalize();
		SyntheticGBuffer gbuffer(w, h);
		const uint8_t band_material[4][4] = { { 255, 77, 0, 1 }, { 255, 128, 0, 2 }, { 200, 128, 0, 3 }, { 0, 0, 0, 0 } };
		for (int y = 0; y < h; ++y)
			for (int x = 0; x < w; ++x)
			{
				std::memcpy(&gbuffer.material[((size_t)y * w + x) * 4], band_material[std::min(x * 4 / w, 3)], 4);
				gbuffer.depth[(size_t)y * w + x] = y < h / 5 ? 0.0f : 0.02f;
			}

		Camera cam;
		cam.position = vec3(0.0f, 5.0f, -10.0f);
		cam.target   = vec3(0.0f, 0.0f, 0.0f);
		cam.set_projection_params(math::pi / 4, kReferenceAspect, 0.1f, 1000.0f);
		cam.update();

		auto render = [&](auto& pipeline, bool rtx_reference, auto setup)
		{
			auto sink = make_sink(w, h, 1, 1, HAL::Format::R16G16B16A16_FLOAT);
			pipeline.fGT_ProduceGBuffer.render_func   = [&](auto& data, FrameContext& ctx) { gbuffer.upload(data, ctx); };
			pipeline.fGT_CopyResultToSink.render_func = [](auto& data, FrameContext& ctx)
			{
				ctx.get_list()->get_copy().copy_texture(data.FGT_Sink.info->resource, 0, data.ResultTexture.info->resource, 0);
			};
			setup(pipeline);

			GraphRunner r;
			r.graph.get_context<ViewportInfo>().frame_size   = { w, h };
			r.graph.get_context<ViewportInfo>().upscale_size = { w, h };
			r.graph.get_context<SkyInfo>().sun_dir = sun;
			r.graph.get_context<Table::Shadows::VSM::VSMSelectors>().supported = false;
			r.graph.get_context<Table::Shadows::VSM::VSMSelectors>().shadow_source = rtx_reference ? Shadows::VSM::ShadowSource::RTXReference : Shadows::VSM::ShadowSource::VSM;
			r.graph.get_context<Table::Raytrace::RenderDeviceCapabilities>().rtx_supported = rtx_reference;
			r.on_frame = [&](Graph& g)
			{
				g.add_slot_generator([&](Graph& g)
				{
					Slots::Frame::FrameInfo fi;
					fi.GetSunDir().xyz     = sun;
					fi.GetCamera()         = cam.camera_cb.current;
					fi.GetPrevCamera()     = cam.camera_cb.current;
					fi.GetBrdf()           = EngineAssets::brdf.get_asset()->get_texture()->texture_3d().texture_3d;
					fi.GetBestFitNormals() = EngineAssets::best_fit_normals.get_asset()->get_texture()->texture_2d().texture_2d;
					g.register_slot_setter(fi.compile(*g.builder.current_frame));
				});
			};
			r.run_frames(pipeline, sink, ivec2(w, h));
			return read_sink(sink.get());
		};

		FGT_VSMUnshadowedPipeline vsm_pipeline;
		VSM vsm(vsm_pipeline);
		auto vsm_result = render(vsm_pipeline, false, [](auto&) {});

		const std::vector<uint8_t> lit(size_t(w) * h, 255);
		FGT_NRDShadowCombinePipeline nrd_pipeline;
		auto nrd_result = render(nrd_pipeline, true, [&](auto& p)
		{
			p.fGT_ProduceShadow.render_func = [&](auto& data, FrameContext& ctx)
			{
				ctx.get_list()->get_copy().update_texture(data.VSM_ShadowDenoised.info->resource, ivec3(0, 0, 0), ivec3(w, h, 1), 0,
					reinterpret_cast<const char*>(lit.data()), w);
			};
		});

		auto& a = vsm_result->array[0]->mips[0];
		auto& b = nrd_result->array[0]->mips[0];
		int differs_from_diffuse = 0;
		for (int y = h / 5; y < h; ++y)
			for (int x = 0; x < w; ++x)
			{
				auto pa = reinterpret_cast<const uint16_t*>(a->data.data() + (size_t)y * a->width_stride) + x * 4;
				auto pb = reinterpret_cast<const uint16_t*>(b->data.data() + (size_t)y * b->width_stride) + x * 4;
				const vec3 diffuse = gbuffer.unshadowed(x, y, sun);
				const float d[3] = { diffuse.x, diffuse.y, diffuse.z };
				for (int c = 0; c < 3; ++c)
				{
					const float want = half_to_float_normal(pa[c]), got = half_to_float_normal(pb[c]);
					if (!(std::abs(got - want) <= 2e-3f + 2e-3f * want))
						throw Test::TestFailure("pixel (" + std::to_string(x) + "," + std::to_string(y) + ") channel "
							+ std::to_string(c) + " is " + std::to_string(got) + " with NRD_ShadowCombine, " + std::to_string(want) + " with VSM");
					if (std::abs(want - d[c]) > 2e-3f + 2e-3f * d[c])
						++differs_from_diffuse;
				}
			}

		// Guards the comparison itself: if neither source added any lobe, the match above is vacuous.
		if (differs_from_diffuse == 0)
			throw Test::TestFailure("no pixel differs from the plain diffuse term; the lobes were never exercised");
	}

	// VSM_DepthAnalysis on async compute over a synthetic depth buffer (a far
	// ramp plus a nearer box inside the analysed central region), 16 frames.
	// Faulted the device on NVIDIA Vulkan with sparse depth on. Checked: no
	// device loss, and the measured minimum world-space texel size equals the
	// shader's formula evaluated on the CPU (vsm_depth_analysis.hlsl).
	TEST(RenderSystem.FrameGraph, Effect_VSM_DepthAnalysis_MultiFrame)
	{
		constexpr int w = kReferenceWidth, h = kReferenceHeight;
		SyntheticGBuffer gbuffer(w, h);
		for (int y = 0; y < h; ++y)
			for (int x = 0; x < w; ++x)
			{
				const bool box = x > w * 0.45f && x < w * 0.60f && y > h * 0.40f && y < h * 0.65f;
				gbuffer.depth[(size_t)y * w + x] = box ? 0.05f : 0.002f + 0.018f * y / h;   // reversed-Z: larger = nearer
			}

		Camera cam;
		cam.position = vec3(0.0f, 5.0f, -10.0f);
		cam.target   = vec3(0.0f, 0.0f, 0.0f);
		cam.set_projection_params(math::pi / 4, kReferenceAspect, 0.1f, 1000.0f);
		cam.update();

		// The shader's formula on the CPU: min over the central half of
		// 2 * |wpos - camera| * tan(fov/2) / height, wpos reconstructed from depth.
		float expected = std::numeric_limits<float>::max();
		const float tan_half_fov = std::tan(math::pi / 8);
		for (int y = h / 4; y < h / 4 + h / 2; ++y)
			for (int x = w / 4; x < w / 4 + w / 2; ++x)
			{
				const float d = gbuffer.depth[(size_t)y * w + x];
				const vec2  tc((x + 0.5f) / w, (y + 0.5f) / h);
				vec4 p = vec4(tc.x * 2 - 1, -(tc.y * 2 - 1), d, 1) * cam.get_inv_view_proj();
				const vec3 wpos = vec3(p.x / p.w, p.y / p.w, p.z / p.w);
				expected = std::min(expected, 2.0f * (wpos - cam.position).length() * tan_half_fov / float(h));
			}

		auto sink = make_sink();   // unused: VSM_DepthAnalysis is [Required]
		FGT_VSMDepthAnalysisPipeline p;
		VSM vsm(p);
		p.fGT_ProduceGBuffer.render_func = [&](auto& data, FrameContext& ctx) { gbuffer.upload(data, ctx); };

		GraphRunner r;
		r.graph.get_context<Table::Shadows::VSM::VSMSelectors>().supported = true;
		r.graph.get_context<ViewportInfo>().frame_size   = { w, h };
		r.graph.get_context<ViewportInfo>().upscale_size = { w, h };
		r.on_frame = [&](Graph& g)
		{
			g.add_slot_generator([&](Graph& g)
			{
				Slots::Frame::FrameInfo fi;
				fi.GetCamera()         = cam.camera_cb.current;
				fi.GetPrevCamera()     = cam.camera_cb.current;
				fi.GetBrdf()           = EngineAssets::brdf.get_asset()->get_texture()->texture_3d().texture_3d;
				fi.GetBestFitNormals() = EngineAssets::best_fit_normals.get_asset()->get_texture()->texture_2d().texture_2d;
				g.register_slot_setter(fi.compile(*g.builder.current_frame));
			});
		};
		r.run_frames(p, sink, ivec2(w, h));

		const float measured = vsm.measured_texel_size();
		if (!(std::abs(measured - expected) <= 1e-3f * expected))
			throw Test::TestFailure("measured texel size " + std::to_string(measured)
				+ ", expected " + std::to_string(expected));
	}
}

namespace
{
	// Ground (plane.obj: 20x20 at y = 0) and the same plane scaled into a square
	// occluder above it. The GBuffer is ray cast on the CPU against the same two
	// squares, so it matches what VSM_RenderPages draws into the atlas.
	struct VSMShadowScene
	{
		static constexpr float ground_half = 10.0f, occluder_half = 1.5f, occluder_y = 2.0f;
		// Ground pixels this close (world units, on the occluder's plane) to the
		// shadow edge are penumbra and go unchecked.
		static constexpr float penumbra_margin = 0.6f;

		enum class Expect : uint8_t { None, Lit, Shadowed };

		std::shared_ptr<Scene> scene = std::make_shared<Scene>();
		std::vector<Expect>    expect;

		VSMShadowScene()
		{
			auto ground   = std::make_shared<MeshAssetInstance>(EngineAssets::plane.get_asset());
			auto occluder = std::make_shared<MeshAssetInstance>(EngineAssets::plane.get_asset());
			// Rotated pi about X, facing down: VSMDepthDraw culls front faces, so
			// the light has to see the occluder's back faces.
			mat4x4 m;
			m.identity();
			m.a11 = occluder_half / ground_half;
			m.a22 = -1.0f;
			m.a33 = -occluder_half / ground_half;
			m.a42 = occluder_y;
			occluder->set_local_transform(m);
			scene->add_child(ground);
			scene->add_child(occluder);
			scene->update_transforms();
		}

		// Flat-shaded GBuffer of the ground only, seen from `cam`: normals up, one
		// albedo; and for every pixel whether the sun is clearly visible or clearly
		// blocked by the occluder. The occluder still casts its shadow -- the
		// atlas is drawn from the scene meshes -- but stays out of the GBuffer:
		// its own surface self-shadows from its atlas depth, a noisy biased
		// region that differs across vendors and frame timing.
		void fill(SyntheticGBuffer& g, const Camera& cam, vec3 sun)
		{
			expect.assign((size_t)g.w * g.h, Expect::None);
			const vec3 o = cam.position;
			for (int y = 0; y < g.h; ++y)
				for (int x = 0; x < g.w; ++x)
				{
					const size_t i = (size_t)y * g.w + x;
					vec4 p = vec4((x + 0.5f) / g.w * 2 - 1, -((y + 0.5f) / g.h * 2 - 1), 0.5f, 1) * cam.get_inv_view_proj();
					const vec3 d = (vec3(p.x / p.w, p.y / p.w, p.z / p.w) - o).normalize();

					static constexpr uint8_t albedo[4] = { 200, 180, 160, 0 };
					std::memcpy(&g.albedo[i * 4], albedo, 4);
					g.normals[i * 4 + 0] = 128; g.normals[i * 4 + 1] = 255; g.normals[i * 4 + 2] = 128; g.normals[i * 4 + 3] = 255;

					const float t = std::abs(d.y) < 1e-6f ? -1.0f : -o.y / d.y;
					const vec3  q = o + d * t;
					if (t <= 0 || std::abs(q.x) > ground_half || std::abs(q.z) > ground_half)
					{
						g.depth[i] = 0.0f;
						continue;
					}
					vec4 c = vec4(q.x, q.y, q.z, 1) * cam.get_view_proj();
					g.depth[i] = c.z / c.w;

					const vec3  r    = q + sun * ((occluder_y - q.y) / sun.y);
					const float edge = std::max(std::abs(r.x), std::abs(r.z)) - occluder_half;
					expect[i] = edge < -penumbra_margin ? Expect::Shadowed
							  : edge >  penumbra_margin ? Expect::Lit : Expect::None;
				}
		}
	};

	// The whole VSM chain over VSMShadowScene for 16 frames (sparse atlas page
	// rendering, Hi-Z, depth analysis, blocker classify/search, resolve),
	// failing on device loss. Then the last frame's result: clearly lit ground
	// is the unshadowed N.L * albedo, clearly shadowed ground is black.
	void run_vsm_full_chain(bool move_camera, const char* golden, bool quanta = false)
	{
		if (!RenderSystem::get().get_device().is_tiled_depth_supported())
			throw Test::TestSkipped("no sparse depth textures for the VSM atlas");
		if (quanta && !RenderSystem::get().get_device().is_mesh_shader_supported())
			throw Test::TestSkipped("the Quanta shadow draw needs mesh shaders");

		// The GBuffer here is synthetic, so this only changes how VSM_RenderPages draws the occluder.
		struct QuantaDraw
		{
			explicit QuantaDraw(bool on) { Quanta::set_draw_enabled(on); }
			~QuantaDraw() { Quanta::set_draw_enabled(false); }
		} quanta_draw(quanta);

		constexpr int w = Test::kReferenceWidth, h = Test::kReferenceHeight;
		const vec3 sun = vec3(0.35f, 1.0f, 0.25f).normalize();
		SyntheticGBuffer gbuffer(w, h);
		VSMShadowScene world;

		Camera cam;
		auto place_camera = [&](int frame)
		{
			const float a = move_camera ? 0.05f * frame : 0.0f;
			cam.position = vec3(-9.0f * std::sin(a), 7.0f, -9.0f * std::cos(a));
			cam.target   = vec3(0.0f, 0.0f, 0.0f);
			cam.set_projection_params(math::pi / 4, Test::kReferenceAspect, 0.1f, 100.0f);
			cam.update();
		};

		auto sink = make_sink(w, h, 1, 1, HAL::Format::R16G16B16A16_FLOAT);
		FGT_VSMFullChainPipeline p;
		VSM        vsm(p);
		BlueNoise  blue_noise(p);
		vsm.attach_scene(world.scene);
		vsm.set_position(sun);
		p.fGT_ProduceGBuffer.render_func   = [&](auto& data, FrameContext& ctx) { gbuffer.upload(data, ctx); };
		p.fGT_CopyResultToSink.render_func = [](auto& data, FrameContext& ctx)
		{
			ctx.get_list()->get_copy().copy_texture(data.FGT_Sink.info->resource, 0, data.ResultTexture.info->resource, 0);
		};

		GraphRunner r;
		r.graph.get_context<ViewportInfo>().frame_size   = { w, h };
		r.graph.get_context<ViewportInfo>().upscale_size = { w, h };
		r.graph.get_context<SkyInfo>().sun_dir            = sun;
		r.graph.get_context<SceneInfo>().scene           = world.scene;
		r.graph.get_context<CameraInfo>().cam            = &cam;
		int frame = 0;
		r.on_frame_start = [&](Graph& g)
		{
			place_camera(frame++);
			world.fill(gbuffer, cam, sun);
			world.scene->update(*g.builder.current_frame);
			if (RenderSystem::get().get_device().is_rtx_supported())
				RTX::get().update();
		};
		r.on_frame = [&](Graph& g)
		{
			vsm.update_frame(g);
			vsm.pass_data(g.builder);
			g.add_slot_generator([&](Graph& g) { vsm.plan_frame(g); });
			g.add_slot_generator([&](Graph& g)
			{
				Slots::Frame::FrameInfo fi;
				fi.GetSunDir().xyz     = sun;
				fi.GetCamera()         = cam.camera_cb.current;
				fi.GetPrevCamera()     = cam.camera_cb.prev;
				fi.GetBrdf()           = EngineAssets::brdf.get_asset()->get_texture()->texture_3d().texture_3d;
				fi.GetBestFitNormals() = EngineAssets::best_fit_normals.get_asset()->get_texture()->texture_2d().texture_2d;
				g.register_slot_setter(fi.compile(*g.builder.current_frame));
			});
			g.add_slot_generator([&](Graph& g) { g.register_slot_setter(world.scene->compiled_scene); });
		};
		r.run_frames(p, sink, ivec2(w, h));

		auto result = read_sink(sink.get());
		auto& mip = result->array[0]->mips[0];
		size_t lit = 0, shadowed = 0, wrong_lit = 0, wrong_shadowed = 0;
		std::string first_wrong;
		for (int y = 0; y < h; ++y)
			for (int x = 0; x < w; ++x)
			{
				const auto e = world.expect[(size_t)y * w + x];
				if (e == VSMShadowScene::Expect::None) continue;
				auto px = reinterpret_cast<const uint16_t*>(mip->data.data() + (size_t)y * mip->width_stride) + x * 4;
				const float got[3] = { half_to_float_normal(px[0]), half_to_float_normal(px[1]), half_to_float_normal(px[2]) };
				const vec3  lit_value = gbuffer.unshadowed(x, y, sun);
				const float want[3] = { lit_value.x, lit_value.y, lit_value.z };
				bool ok = true;
				for (int c = 0; c < 3; ++c)
				{
					const float exp = e == VSMShadowScene::Expect::Lit ? want[c] : 0.0f;
					ok &= std::abs(got[c] - exp) <= 2e-3f + 2e-3f * exp;
				}
				(e == VSMShadowScene::Expect::Lit ? lit : shadowed)++;
				if (!ok)
				{
					(e == VSMShadowScene::Expect::Lit ? wrong_lit : wrong_shadowed)++;
					if (first_wrong.empty())
						first_wrong = "(" + std::to_string(x) + "," + std::to_string(y) + ") expected "
							+ (e == VSMShadowScene::Expect::Lit ? "lit" : "shadowed") + ", got "
							+ std::to_string(got[0]) + "," + std::to_string(got[1]) + "," + std::to_string(got[2]);
				}
			}

		if (lit == 0 || shadowed == 0)
			throw Test::TestFailure("scene has " + std::to_string(lit) + " lit and " + std::to_string(shadowed)
				+ " shadowed ground pixels to check; the camera misses the shadow");
		// A handful of pixels at the PCSS search footprint's edge may disagree.
		if (wrong_lit > lit / 1000 || wrong_shadowed > shadowed / 1000)
			throw Test::TestFailure(std::to_string(wrong_lit) + "/" + std::to_string(lit) + " lit and "
				+ std::to_string(wrong_shadowed) + "/" + std::to_string(shadowed) + " shadowed pixels wrong, first "
				+ first_wrong);

		if (golden)
			// The PCSS penumbra edge is noise-sampled; a sliver of its pixels lands
			// differently across vendors and as the depth-analysis feedback settles.
			Test::check_texture_data_reference(result, golden, { .tolerance = 6, .max_mismatch_fraction = 0.002 });
	}
}

export namespace Test
{
	// The VSM device loss on NVIDIA Vulkan showed within 5-8 frames of scene
	// passes: VSM_RenderPages/VSM_DepthAnalysis with sparse depth on.
	TEST(RenderSystem.FrameGraph, Effect_VSM_FullChain_MultiFrame)
	{
		run_vsm_full_chain(false, "fg_vsm_full_chain");
	}

	// Same, with the camera orbiting: pages are invalidated and re-rendered
	// every frame instead of staying cached.
	TEST(RenderSystem.FrameGraph, Effect_VSM_FullChain_MovingCamera)
	{
		run_vsm_full_chain(true, nullptr);
	}

	// The same shadow, with the occluder drawn from Quanta's cut (VSMDepthDraw's Quanta permutation): the lit and
	// shadowed ground must come out the same, so the grid of (node, page) groups reaches the right pages.
	TEST(RenderSystem.FrameGraph, Effect_VSM_FullChain_QuantaDraw)
	{
		run_vsm_full_chain(false, nullptr, true);
	}

	// ... and with the pages invalidated and redrawn every frame.
	TEST(RenderSystem.FrameGraph, Effect_VSM_FullChain_QuantaDrawMovingCamera)
	{
		run_vsm_full_chain(true, nullptr, true);
	}

	// VSM's tile lists are [Counted] buffers: the append counter sits at the
	// start, the elements at Device::counter_prefix(stride). A shader appends a
	// known tile set into a list declared the same way; the raw buffer is
	// copied out and checked: the counter equals the appended count, and the
	// elements after the prefix are exactly that set.
	TEST(RenderSystem.FrameGraph, VSM_TileLists_CounterLayout)
	{
		constexpr uint gx = 37, gy = 23;
		std::set<std::pair<uint, uint>> expected;
		for (uint y = 0; y < gy; ++y)
			for (uint x = 0; x < gx; ++x)
				if ((x * 7 + y * 3) % 5 == 0)   // fgt_append_tiles.hlsl
					expected.insert({ x, y });

		const uint64 prefix = RenderSystem::get().get_device().counter_prefix(sizeof(uint2));
		HAL::Resource::ptr result;
		uint64 bytes = 0;

		auto sink = make_sink();   // unused by this pipeline
		FGT_TileListPipeline p;
		p.fGT_AppendTiles.render_func = [&](auto& data, FrameContext& ctx)
		{
			auto& compute = ctx.get_list()->get_compute();
			compute.clear_counter(*data.FGT_TileList);
			Slots::FrameGraphTests::FGTAppendTiles tiles;
			tiles.GetGrid()  = uint2(gx, gy);
			tiles.GetTiles() = data.FGT_TileList->append_structured_buffer;
			compute.set(tiles);
			compute.set_pipeline<PSOS::FrameGraphTests::FGTAppendTiles>();
			compute.dispatch(ivec2(gx, gy), ivec2{ 8, 8 });
		};
		p.fGT_CopyTileList.render_func = [&](auto& data, FrameContext& ctx)
		{
			result = data.FGT_TileListCopy.info->resource;
			auto* list = data.FGT_TileList.info->resource.get();
			bytes = list->get_desc().as_buffer().size_in_bytes;
			ctx.get_list()->get_copy().copy_buffer(result.get(), 0, list, 0, bytes);
		};
		GraphRunner r;
		r.run(p, sink);
		ASSERT_TRUE(result != nullptr);
		ASSERT_TRUE(bytes >= prefix + expected.size() * sizeof(uint2));

		std::vector<std::byte> raw(bytes);
		auto list = RenderSystem::get().get_device().get_upload_list();
		auto done = list->get_copy().read_buffer(result.get(), 0, bytes, [&](std::span<std::byte> data)
		{
			std::memcpy(raw.data(), data.data(), std::min(data.size(), raw.size()));
		});
		list->execute_and_wait();
		done.wait();

		uint counter = 0;
		std::memcpy(&counter, raw.data(), sizeof(counter));
		ASSERT_EQ(uint(expected.size()), counter);

		std::set<std::pair<uint, uint>> appended;
		for (uint i = 0; i < counter; ++i)
		{
			uint tile[2];
			std::memcpy(tile, raw.data() + prefix + i * sizeof(uint2), sizeof(tile));
			if (!expected.contains({ tile[0], tile[1] }) || !appended.insert({ tile[0], tile[1] }).second)
				throw Test::TestFailure("element " + std::to_string(i) + " at byte " + std::to_string(prefix + i * sizeof(uint2))
					+ " is (" + std::to_string(tile[0]) + "," + std::to_string(tile[1]) + "), not an expected tile or a duplicate");
		}
	}
}
