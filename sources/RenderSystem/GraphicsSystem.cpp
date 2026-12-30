module Graphics:System;

import RenderSystem;
import :RTX;
import :AssetRenderer;
import :TextureAsset;
import :Asset;
import :EngineAssets;
import :FontAsset;
import :Materials.UniversalMaterial;
import :MeshAsset;
import :NRD;
import :QuantaResidency;
import :TextureStreaming;
import :UpscalingDLSS;
import GUI;
import Core;
import HAL;
import TextEngine;

std::shared_ptr<GraphicsSystem> GraphicsSystem::create_singleton()
{
	if (!RenderSystem::create()) return nullptr;

	AssetManager::create();

	{
		const auto set_font = [](Text::Engine::Role role, auto& engine_asset)
		{
			if (auto font = engine_asset.get_asset())
				Text::Engine::get().set_font(role, convert(font->get_name()), font->get_data());
		};
		set_font(Text::Engine::Role::Sans,  EngineAssets::default_font);
		set_font(Text::Engine::Role::Mono,  EngineAssets::mono_font);
		set_font(Text::Engine::Role::Emoji, EngineAssets::emoji_font);
	}

	auto result = std::make_shared<GraphicsSystem>();
	result->startup_total = 1 + static_cast<uint>(engine_asset_preloaders().size());   // ray tracing, assets

	if (!RenderSystem::background_startup)
	{
		result->start_streamline();
		dlss_started = true;
		result->load_engine_assets();
		result->finish_startup();
	}

	return result;
}

void GraphicsSystem::start_background_startup(async::task<> before_assets)
{
	RenderSystem::get().build_background_psos();
	streamline_task = thread_pool::get().enqueue({ .name = L"start_streamline" }, [this] { start_streamline(); });

	++startup_total;   // before_assets
	std::vector<async::task<>> before;
	before.push_back(before_assets.then([this](const async::task<>& step)
		{
			run_startup_step([&] { step.get(); });
			++startup_finished;
		}));
	// Before the assets: a material registers with it.
	before.push_back(async::run({ .name = L"create_rtx" }, [this] { create_rtx(); }));

	startup_task = async::when_all(std::move(before))
		.then([this] { return load_engine_assets_async(false); })
		.then([this] { return load_engine_assets_async(true); });
}

void GraphicsSystem::create_rtx()
{
	run_startup_step([]
	{
		if (RenderSystem::get().get_device().is_rtx_supported())
			RTX::create();
	});
	// Creates the denoiser instances (CPU only) here instead of in the first frame.
	run_startup_step([] { Nvidia::NRD::get().smoke_test(); });
	++startup_finished;
}

async::task<> GraphicsSystem::load_engine_assets_async(bool meshes)
{
	std::vector<async::task<>> loads;
	for (auto& preloader : engine_asset_preloaders())
	{
		if (preloader.is_mesh != meshes || startup_cancelled)
			continue;

		loads.push_back(preloader.get_async().then([this](const async::task<>& load)
			{
				run_startup_step([&] { load.get(); });
				++startup_finished;
			}));
	}
	return async::when_all(std::move(loads));
}

void GraphicsSystem::wait_for_startup()
{
	if (auto task = std::exchange(startup_task, {}); task.valid())
		task.get();
}

void GraphicsSystem::start_streamline()
{
	PROFILE(L"start_streamline");
	run_startup_step([] { RenderSystem::get().get_device().start_streamline(); });
	streamline_finished = true;
}

void GraphicsSystem::run_startup_step(const std::function<void()>& step)
{
	try
	{
		step();
	}
	catch (const std::exception& e)
	{
		// In the background nobody is there to catch it, and a step that never finishes would leave the app loading forever.
		if (!RenderSystem::background_startup)
			throw;
		Log::get() << Log::level_error << "a startup step failed: " << e.what() << Log::endl;
	}
}

void GraphicsSystem::load_engine_assets()
{
	PROFILE(L"load_engine_assets");

	// Before the assets: a material registers with it.
	create_rtx();

	// Force-load engine assets (brdf, best_fit_normals, sky/SMAA LUTs, etc.)
	// now, while the device and AssetManager are up but before any frame
	// uses them. Left lazy, an engine asset first used inside a render pass is
	// deserialized mid-frame in COMMON and consumed before its deferred
	// promote runs -> D3D12 #1334. Centralised here so it is not any single
	// pass's responsibility (brdf, for one, is used by both PSSM and the
	// AssetRenderer).
	for (auto& preloader : engine_asset_preloaders())
	{
		if (startup_cancelled)
			return;
		run_startup_step(preloader.get);
		++startup_finished;
	}
}

void GraphicsSystem::finish_startup()
{
	wait_for_startup();

	AssetRenderer::create();
}

void GraphicsSystem::cancel_startup()
{
	startup_cancelled = true;
	run_startup_step([this] { wait_for_startup(); });
	if (streamline_task.valid())
		streamline_task.wait();
}

GraphicsSystem::~GraphicsSystem()
{
	cancel_startup();
	// The shader managers reset below are what a PSO being built loads its shaders from.
	RenderSystem::get().get_device().get_engine_pso_holder().cancel();
	AssetManager::get().wait_for_saves();
	RenderSystem::get().get_device().wait_idle();
	Nvidia::NRD::reset();
	Nvidia::Streamline::reset();
	GUI::NinePatch::reset();
	GUI::Renderer::reset_backdrop();
	AssetRenderer::reset();
	Skin::reset();
	HAL::Texture::reset_manager();
	HAL::PixelShader::reset_manager();
	HAL::VertexShader::reset_manager();
	HAL::DomainShader::reset_manager();
	HAL::HullShader::reset_manager();
	HAL::GeometryShader::reset_manager();
	HAL::ComputeShader::reset_manager();
	GUI::Elements::FlowGraph::Manager::reset();
	Profiler::reset();
	Text::Engine::reset();
	RTX::reset();
	TextureAssetRenderer::reset();
	AssetManager::reset();
	Materials::PipelineManager::reset();
	UniversalNodesManager::reset();
	UniversalMeshInstanceManager::reset();
	UniversalMaterialInfoPartManager::reset();
	UniversalRTXManager::reset();
	UniversalMeshletMaskManager::reset();
	Quanta::Residency::reset();
	TextureStreaming::Manager::reset();
	RenderSystem::get().get_device().stop_all();
	RenderSystem::reset();
}

HAL::Device& GraphicsSystem::get_device() { return RenderSystem::get().get_device(); }
