export module Graphics:MeshRenderer;

import Core;
import HAL;
import :Context;
import :Scene;
import :SceneObject;
import :TextureAsset;
import :MeshAsset;
import :CullCapture;

using namespace HAL;
export
{

// Indirect mesh draws over DrawMeshCommands (draw_data.hlsl). Vulkan finds each
// draw's command by DrawIndex through this IndirectDraw binding; on D3D12 the
// command signature writes the draw id into the same slot per draw, over it.
// After set_pipeline, which resets the slot to draw_id_none.
inline void exec_draw_mesh_indirect(HAL::GraphicsContext& graphics, HAL::StructuredBufferView<DrawMeshCommand>& commands, uint max_commands)
{
	Slots::Meshes::IndirectDraw draw;
	draw.GetCommands() = commands.structured_buffer;
	draw.GetBase()     = 0;
	graphics.set(draw);
	graphics.exec_indirect(commands, max_commands);
}

class SceneRenderer
{

    public:
        virtual ~SceneRenderer();

        using ptr = s_ptr<SceneRenderer>;

        virtual  bool add_object(Graphics::Renderable* obj) = 0;
        virtual void render(MeshRenderContext::ptr c, Scene::ptr obj) = 0;;

		virtual void iterate(MeshType mesh_type, std::function<void(SceneObject::ptr&)> f)=0;
};
struct MatInfo
{
	int index;
	int draw_count;
};


class MainRenderer
{
        std::set<SceneRenderer::ptr> renderers;

    public:
        using ptr = s_ptr<MainRenderer>;


        void register_renderer(SceneRenderer::ptr r);

        template<class T>
        void register_renderer(T r)
        {
            renderers.insert(std::static_pointer_cast<SceneRenderer>(r));
        }
        void render(MeshRenderContext::ptr c, Scene::ptr obj);

		void iterate(MeshType mesh_type, std::function<void(SceneObject::ptr&)> f);
};

class MeshRenderer : public SceneRenderer, public events::prop_handler, VariableContext
{
		TextureAsset::ptr best_fit_normals;

        //    MeshRenderContext::ptr mesh_render_context;
        virtual bool add_object(Graphics::Renderable* obj) override;

        virtual void render(MeshRenderContext::ptr mesh_render_context, Scene::ptr obj) override;

		void iterate(MeshType mesh_type,  std::function<void(SceneObject::ptr&)> f) override;
		// gatherData supplies the shader-side bound check; dispatch_args (when
		// non-null) drives an indirect dispatch, otherwise direct_count is used
		// for a CPU-sized direct dispatch (count known on CPU — no indirect).
		// capture_stage: when non-null, the gather stamps every mesh it draws into
		// `capture` with this stage.
		void  render_meshes(MeshRenderContext::ptr mesh_render_context, Scene::ptr scene, std::map<size_t, Materials::Pipeline::ptr>& pipelines, Slots::Meshes::GatherPipelineGlobal::Compiled& gather_data, bool need_culling, HAL::StructuredBufferView<DispatchArguments>* dispatch_args, uint direct_count, bool hiz_occlusion, std::optional<CullCapture::Stage> capture_stage = std::nullopt, bool walk_lod = false);
		// The GBuffer draw on a GPU without mesh shaders: every mesh part of the scene drawn directly (indexed,
		// one draw each, no GPU culling) through its material's vertex-stage pipeline.
		void  render_vertex_front_end(MeshRenderContext::ptr mesh_render_context, Scene::ptr scene);
		void  draw_boxes(MeshRenderContext::ptr mesh_render_context, Scene::ptr scene);
		void  generate_boxes(MeshRenderContext::ptr mesh_render_context, Slots::Meshes::GatherPipelineGlobal::Compiled& gather_data, HAL::StructuredBufferView<DispatchArguments>* dispatch_args, uint direct_count);
		void  gather_rendered_boxes(MeshRenderContext::ptr mesh_render_context, Scene::ptr scene, bool invisible_too);
		// Culls the scene's mesh parts of the context's type against its camera's frustum through Scene::Bvh. False when
		// there is no BVH to use or no camera: the caller scans the whole list. On true, bvh_culler holds the list.
		bool  bvh_cull(MeshRenderContext::ptr mesh_render_context, Scene::ptr scene);

		SceneBvhCuller bvh_culler;


		VirtualGPUBuffer<Table::Meshes::BoxInfo>::ptr commands_boxes;
		VirtualGPUBuffer<DrawMeshCommand>::ptr commands_buffer[8];


		// Indirect args written by the producer shaders (InterlockedMax) and
		// zeroed per stage via clear_uav (CLEAR sync = real barrier before the
		// COMPUTE producers) — no InitDispatch round trips.
		HAL::StructuredBufferView<DispatchArguments> gather_meshes_args; // sized by commands_boxes count
		HAL::StructuredBufferView<DispatchArguments> render_args;        // sized by meshes_ids count
		HAL::StructuredBufferView<DispatchArguments> retest_args;        // sized by meshes_invisible_ids count


		HAL::StructuredBufferView<DrawIndexedArguments> draw_boxes_first;
		HAL::StructuredBufferView<vec4> vertex_buffer;
		HAL::IndexBuffer index_buffer;
		VirtualGPUBuffer<uint>::ptr visible_boxes;
		VirtualGPUBuffer<uint>::ptr meshes_ids;
		VirtualGPUBuffer<uint>::ptr meshes_invisible_ids;

		Slots::Meshes::GatherPipelineGlobal::Compiled gather_visible;
		Slots::Meshes::GatherPipelineGlobal::Compiled gather_invisible;
		Slots::Meshes::GatherPipelineGlobal::Compiled gather_boxes_commands;

		Slots::Meshes::GatherMeshesBoxes::Compiled gather_neshes_boxes_compiled;

		Slots::Meshes::DrawBoxes::Compiled draw_boxes_compiled;
		Slots::Meshes::GatherBoxes::Compiled gather_boxes_compiled;
    public:
        unsigned int rendered_simple;
        unsigned int rendered_instanced;
        unsigned int instances_count;

        Variable<bool> draw_meshes = { true, "Draw meshes", this };
        Variable<bool> use_gpu_occlusion = { true,"GPU culling", this };
        // The first culling stage tests only the mesh parts the scene BVH leaves inside the frustum instead of
        // every part of the scene. Off scans the whole list.
        Variable<bool> use_scene_bvh = { true,"Scene BVH", this };
        // Whether the last frame's first culling stage took the BVH's list (false: it scanned the whole scene).
        bool bvh_used = false;
        // The buffer holding, in its first dword, how many mesh parts the last BVH cull handed to the box gather.
        HAL::Buffer::ptr bvh_candidate_counter() { return bvh_culler.count_buffer(); }
        // Additive on top of use_gpu_occlusion's instance-level box test --
        // per-meshlet Hi-Z check in the AS, for objects partly occluded
        // within an otherwise-visible instance. Independent toggle to A/B
        // its cost/benefit separately.
        Variable<bool> use_meshlet_hiz_occlusion = { true,"Meshlet Hi-Z occlusion", this };
	/*	Variable<bool> use_cpu_culling = Variable<bool>(false, "use_cpu_culling", this);
		Variable<bool> use_gpu_culling = Variable<bool>(false, "use_gpu_culling", this);
		Variable<bool> clear_depth = Variable<bool>(true, "clear_depth", this);*/
	
       // HAL::RootSignature::ptr my_signature;

        // Set only on the main view's renderer: its GBuffer draws record what
        // they drew here while capture->capturing (see CullCapture).
        CullCapture::ptr capture;

        // Set only on the main view's renderer, from FrameInfo::lodThreshold > 0:
        // its GBuffer draws walk the cluster LOD hierarchy (ClusterLod permutations).
        bool cluster_lod = false;

        using ptr = s_ptr<MeshRenderer>;
        MeshRenderer();

};
}