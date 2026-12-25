module Graphics:MaterialAsset;


import :AssetRenderer;

SERIALIZE_IMPL(Materials::Pipeline)
{
    ar& NVP(hash);
    ar& NVP(id);
}

SERIALIZE_IMPL(Materials::Material)
{
    ar& NVP(pipeline_id);
}

SERIALIZE_IMPL(MaterialAsset)
{
    SAVE_PARENT(Asset);
    SAVE_PARENT(Materials::Material);
}

REGISTER_TYPE(MaterialAsset);
CEREAL_REGISTER_POLYMORPHIC_RELATION(Asset, MaterialAsset);
CEREAL_REGISTER_DYNAMIC_INIT(MaterialAsset);
CEREAL_FORCE_REGISTER(MaterialAsset);
CEREAL_FORCE_REGISTER_RELATION(Asset, MaterialAsset);

CEREAL_FORCE_DYNAMIC_INIT(UniversalMaterial);

//////////////////////////////////////////////////////////////////////////
AssetType MaterialAsset::get_type()
{
    return AssetType::Material;
}

MaterialAsset::MaterialAsset(Materials::Material::ptr m)
{

    mark_changed();
}

void MaterialAsset::update_preview(HAL::Texture::ptr preview)
{
    // get() would construct an AssetRenderer on a backend where GraphicsSystem
    // deliberately doesn't create one (Vulkan: no material pipelines yet).
    if (!AssetRenderer::is_good()) return;
    auto self = get_ptr<MaterialAsset>();

    // Previews are drawn on the render thread, which must not wait: a material whose shaders are still
    // compiling draws nothing, so say so and let the caller come back. A loaded material only makes its
    // pipeline on its first draw, so that draw is made (its image is thrown away) to get it started.
    if (!is_ready_to_draw())
    {
        if (!has_pipeline())
            AssetRenderer::get().draw(self, preview);

        AssetRenderer::defer_preview();
        return;
    }

    AssetRenderer::get().draw(self, preview);
}

namespace Materials
{

Pipeline::Pipeline(uint id) : id(id)
{
}

uint Pipeline::get_id()
{
    return id;
}

void Material::set(MeshType type, MeshRenderContext::ptr&)
{
}

void Material::set(RenderType render_type, MeshType type, HAL::GraphicsContext& graphics, bool hiz_occlusion)
{
}

void Material::compile()
{
}

void Material::update()
{
}

size_t Material::get_pipeline_id()
{
    return pipeline_id;
}

}

