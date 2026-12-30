module Graphics:Sky;

import :FrameGraphContext;
import :TextureAsset;
import :MipMapGenerator;
import FrameGraph;
import HAL;
import Generated.Environment;
import Generated.Frame.Common;


using namespace FrameGraph;
using namespace HAL;

#define STRINGIFY(x) #x
#define PPCAT_NX(A, B) A ## B

#define SKY_TEXTURE(name) \
	EngineAsset<TextureAsset> name(PPCAT_NX(L,#name), [] { \
		return new TextureAsset(to_path(L"textures/" STRINGIFY(name) ".dds")); \
	})

namespace EngineAssets
{
	SKY_TEXTURE(transmit);
	SKY_TEXTURE(irradianceTexture);
	SKY_TEXTURE(inscatterTexture);
}

SkyRender::SkyRender()
{
	transmittance = EngineAssets::transmit.get_asset()->get_texture();
	irradiance    = EngineAssets::irradianceTexture.get_asset()->get_texture();
	inscatter     = EngineAssets::inscatterTexture.get_asset()->get_texture();

	// ---- Pass function members ------------------------------------------------

	// CubeSky: renders the atmospheric sky into a static cubemap, re-baked only
	// when the sun direction has changed enough to warrant it -- that decision
	// is CubeSky's [PreSetup] hook plus [RenderCondition] (sky.prism) now, see
	// PassSetupDefault<Passes::Environment::CubeSky>::pre_setup below.

	cubesky_render = [this](Passes::Environment::CubeSky::Context& data, FrameGraph::FrameContext& context)
	{
		auto& sky     = context.graph->get_context<SkyInfo>();
		auto& compute = context.get_list()->get_compute();

		compute.set_pipeline<PSOS::Environment::SkyCube>();

		{
			PROFILE(L"cube_sky_setup");

			Slots::Environment::SkyData skydata;
			skydata.GetInscatter()     = inscatter->texture_3d().texture_3d;
			skydata.GetIrradiance()    = irradiance->texture_2d().texture_2d;
			skydata.GetTransmittance() = transmittance->texture_2d().texture_2d;
			skydata.GetSunDir()        = sky.sun_dir;
			skydata.GetStudio()        = sky.studio;
			skydata.GetStudio_fill()   = sky.studio_fill;
			compute.set(skydata);

			context.graph->set_slot(Slots::Frame::FrameInfo::ID, compute);
		}

		{
			PROFILE(L"cube_sky_faces");

			auto& cube = *data.sky_cubemap;
			auto  size = cube.get_size();

			// Mip 0 of all six faces as one array UAV, so the whole cube is a
			// single dispatch with the face in Z.
			HAL::TextureViewDesc subres;
			subres.mip_slice        = 0;
			subres.mip_levels       = 1;
			subres.first_array_slice = 0;
			subres.array_size       = 6;

			Slots::Environment::SkyFace skyFace;
			skyFace.GetFaces() = cube.resource->create_view<HAL::Texture2DView>(
				compute.get_base(), subres).rw_texture_2d_array;
			compute.set(skyFace);

			compute.dispatch(ivec3(size.x, size.y, 6), ivec3(8, 8, 1));
		}
	};

	// Sky: full-screen sky pass that composites over the GBuffer depth.
	// setup() is fully generated (sky.prism's own [RunAlways]).
	sky_render = [this](Passes::Environment::Sky::Context& data, FrameGraph::FrameContext& context)
	{
		auto& sky     = context.graph->get_context<SkyInfo>();
		auto& compute = context.get_list()->get_compute();

		context.graph->set_slot(Slots::Frame::FrameInfo::ID, compute);

		{
			Slots::Environment::SkyData skydata;
			skydata.GetInscatter()     = inscatter->texture_3d().texture_3d;
			skydata.GetIrradiance()    = irradiance->texture_2d().texture_2d;
			skydata.GetTransmittance() = transmittance->texture_2d().texture_2d;
			skydata.GetDepthBuffer()   = data.GBuffer_Depth->texture_2d;
			skydata.GetSunDir()        = sky.sun_dir;
			skydata.GetStudio()        = sky.studio;
			skydata.GetStudio_fill()   = sky.studio_fill;
			skydata.GetResult()        = data.ResultTexture->rw_texture_2d;
			compute.set(skydata);
		}

		compute.set_pipeline<PSOS::Environment::SkyCompute>();
		compute.dispatch(context.graph->get_context<ViewportInfo>().frame_size, ivec2{ 16, 16 });
	};
}

// ---- PassSetupDefault<Passes::Environment::CubeSky> -------------------------------------
// The sun-direction diff, run once per frame before any pass's setup (sky.prism's
// [PreSetup]). It has to be here rather than inside CubeSky's own setup because
// CubeMapDownsample and CubeMapEnviromentProcessor read the result in their own
// [RenderCondition]s, and nothing orders one pass's setup before another's.
//
// Static, so there is no SkyRender instance to hold the previous direction --
// it lives in Table::Environment::SkyState instead, which is per-Graph and therefore still
// separate between the main and asset pipelines (see its own comment, sky.prism).

extern "C++" void PassSetupDefault<Passes::Environment::CubeSky>::pre_setup(FrameGraph::Graph& graph)
{
	auto& sky   = graph.get_context<SkyInfo>();
	auto& state = graph.get_context<Table::Environment::SkyState>();

	state.sky_changed = ((sky.sun_dir - state.prev_sun_dir).length() > 0.001f)
		|| sky.studio != state.prev_studio || sky.studio_fill != state.prev_studio_fill;

	if (state.sky_changed)
	{
		state.prev_sun_dir      = sky.sun_dir;
		state.prev_studio       = sky.studio;
		state.prev_studio_fill  = sky.studio_fill;
	}
}

// ---- PassDefault<Passes::Environment::CubeMapDownsample> --------------------------------
// Generates mipmaps for the sky cubemap whenever it has been re-baked.
// setup() is fully generated (sky.prism's own [RenderCondition]).

extern "C++" void PassDefault<Passes::Environment::CubeMapDownsample>::render(
	Passes::Environment::CubeMapDownsample::Context& data, FrameContext& context)
{
	MipMapGenerator::get().generate_cube(context.get_list()->get_compute(), *data.sky_cubemap);
}

// ---- PassDefault<Passes::Environment::CubeMapEnviromentProcessor> ----------------------
// Filters the sky cubemap into specular and diffuse IBL targets.
// setup() is fully generated (sky.prism's own [RenderCondition]).

extern "C++" void PassDefault<Passes::Environment::CubeMapEnviromentProcessor>::render(
	Passes::Environment::CubeMapEnviromentProcessor::Context& data, FrameContext& context)
{
	auto& compute = context.get_list()->get_compute();

	{
		Slots::Environment::EnvSource downsample;
		downsample.GetSourceTex() = data.sky_cubemap->texture_cube;
		compute.set(downsample);
	}

	// One mip of a cubemap as a single UAV spanning all six faces.
	auto slice_span = [&](HAL::CubeView& cube, uint mip)
	{
		HAL::TextureViewDesc subres;
		subres.mip_slice        = mip;
		subres.mip_levels       = 1;
		subres.first_array_slice = 0;
		subres.array_size       = 6;

		return cube.resource->create_view<HAL::Texture2DView>(compute.get_base(), subres);
	};

	// Specular filtered cubemap -- every mip of every face in one dispatch. The
	// shader walks a flat index over the concatenated per-mip spans, so the
	// mismatched mip sizes still map to one texel per thread.
	{
		PROFILE(L"env_specular_filter");

		auto& filtered = *data.sky_cubemap_filtered;

		const uint count = filtered.get_desc().as_texture().mip_levels;
		const uint base  = (uint)filtered.get_size().x;

		// EnvFilter carries one array UAV per mip; the 64^2 cubemap is 7 mips.
		ASSERT(count <= 8);

		compute.set_pipeline<PSOS::Environment::CubemapENV>();

		// Value-initialised: only the first `count` targets are filled.
		Slots::Environment::EnvFilter filter{};
		filter.GetSize().x = (uint)data.sky_cubemap->resource->get_desc().as_texture().dimensions.x;
		filter.GetSize().y = count;
		filter.GetSize().z = base;

		uint total = 0;
		for (uint m = 0; m < count; m++)
		{
			uint size = std::max(base >> m, 1u);

			filter.GetTargets()[m] = slice_span(filtered, m).rw_texture_2d_array;
			total += size * size * 6;
		}
		compute.set(filter);

		compute.dispatch(ivec2(total, 1), ivec2(64, 1));
	}

	// Diffuse filtered cubemap -- mip 0 only, so one dispatch with the face in Z.
	{
		PROFILE(L"env_diffuse_filter");

		auto& diffuse = *data.sky_cubemap_filtered_diffuse;
		auto  size    = diffuse.get_size();

		compute.set_pipeline<PSOS::Environment::CubemapENVDiffuse>();

		Slots::Environment::EnvFilter filter{};
		filter.GetSize().x     = (uint)size.x;
		filter.GetSize().y     = 1;
		filter.GetSize().z     = (uint)size.x;
		filter.GetTargets()[0] = slice_span(diffuse, 0).rw_texture_2d_array;
		compute.set(filter);

		compute.dispatch(ivec3(size.x, size.y, 6), ivec3(8, 8, 1));
	}
}
