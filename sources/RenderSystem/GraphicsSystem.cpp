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
import :QuantaResidency;
import :TextureStreaming;
import GUI;
import Core;
import HAL;
import TextEngine;

std::shared_ptr<GraphicsSystem> GraphicsSystem::create_singleton()
{
    if (!RenderSystem::create()) return nullptr;

    if (RenderSystem::get().get_device().is_rtx_supported())
        RTX::create();
    AssetManager::create();

    // Force-load engine assets (brdf, best_fit_normals, sky/SMAA LUTs, etc.)
    // now, while the device and AssetManager are up but before any frame
    // renders. Left lazy, an engine asset first used inside a render pass is
    // deserialized mid-frame in COMMON and consumed before its deferred
    // promote runs -> D3D12 #1334. Centralised here so it is not any single
    // pass's responsibility (brdf, for one, is used by both PSSM and the
    // AssetRenderer).
    preload_engine_assets();
    AssetRenderer::create();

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

    return std::make_shared<GraphicsSystem>();
}

GraphicsSystem::~GraphicsSystem()
{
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
