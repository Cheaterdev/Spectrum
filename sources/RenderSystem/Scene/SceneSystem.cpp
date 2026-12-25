module Graphics:SceneSystem;


import :Context;
import :MeshRenderer;
import :FrameGraphContext;
import FrameGraph;
import HAL;

using namespace FrameGraph;

// setup() is fully generated (scene.prism's own [RunAlways]) -- every
// GBuffer_* field (including the two *Prev-linked ones) is auto-created,
// see scene.prism's own comment.

void PassDefault<Passes::Meshes::Scene>::render(
    Passes::Meshes::Scene::Context& data, FrameGraph::FrameContext& context)
{
    auto& scene_ctx    = context.graph->get_context<SceneInfo>();
    auto& camera_ctx   = context.graph->get_context<CameraInfo>();
    auto& time_ctx     = context.graph->get_context<TimeInfo>();
    auto& command_list = context.get_list();

    MeshRenderContext::ptr ctx(new MeshRenderContext());
    ctx->current_time = static_cast<size_t>(time_ctx.time);
    ctx->priority     = task_priority::High;
    ctx->list         = command_list;
    ctx->cam          = camera_ctx.cam;

    command_list->get_graphics().set_signature(Layouts::DefaultLayout);
    command_list->get_compute().set_signature(Layouts::DefaultLayout);

    GBuffer gbuffer = GBufferViewDesc::actualize(data);
    gbuffer.half_buffer.hiz_depth     = *(data.GBuffer_HiZ);
    gbuffer.half_buffer.hiz_depth_uav = *(data.GBuffer_HiZ_UAV);

    command_list->clear_uav(gbuffer.depth_mips.rw_texture_2d);

    // NormalsPrev / DepthPrev are history-linked and provisioned automatically —
    // not touched here. SpecularPrev history was unused (denoiser roughness-history
    // is disabled) so it's been removed along with the CopyPrev copies.

    {
        RT::Meshes::GBuffer rtv;
        rtv.GetAlbedo()   = gbuffer.albedo.render_target;
        rtv.GetNormals()  = gbuffer.normals.render_target;
        rtv.GetSpecular() = gbuffer.specular.render_target;
        rtv.GetMotion()   = gbuffer.speed.render_target;
        rtv.GetObject_Id() = gbuffer.object_id.render_target;
        rtv.GetMaterial() = gbuffer.material.render_target;
        rtv.GetDepth()    = gbuffer.depth.depth_stencil;
        gbuffer.compiled  = rtv.compile(*command_list);
    }

    {
        RT::Frame::DepthOnly rtv;
        rtv.GetDepth()              = gbuffer.half_buffer.hiz_depth.depth_stencil;
        gbuffer.half_buffer.compiled = rtv.compile(*command_list);
    }

    // Fresh/resized HiZ allocation holds garbage — clear to far (0, reversed-Z)
    // so pass 1 of the occlusion culler can't falsely cull against it.
    if (data.GBuffer_HiZ.is_new())
        command_list->get_graphics().set_rtv(
            gbuffer.half_buffer.compiled, HAL::RTOptions::Default | HAL::RTOptions::ClearDepth);

    ctx->gbuffer = &gbuffer;

    command_list->get_graphics().set_rtv(
        gbuffer.compiled, HAL::RTOptions::Default | HAL::RTOptions::ClearAll);

    context.graph->set_slot(SlotID::FrameInfo, command_list->get_graphics());
    context.graph->set_slot(SlotID::FrameInfo, command_list->get_compute());

    scene_ctx.renderer->render(ctx, scene_ctx.scene);

    command_list->get_copy().copy_texture(
        gbuffer.depth_mips.resource->get_ptr(), 0,
        gbuffer.depth.resource->get_ptr(), 0);
}
