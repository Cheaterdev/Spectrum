export module Graphics:Materials.Values;


import Core;
import :Asset;
import :TextureAsset;

import GUI;
export
{

class VectorType;

struct ShaderParamType:public ::FlowGraph::ParameterType
{
	 int M;
     int N;
     std::string    name;

     bool can_cast(ParameterType* other) override;
     ShaderParamType() = default;
     constexpr  ShaderParamType(int M, int N, std::string name):M(M),N(N), name(name)
    {
        
    }
    virtual ~ShaderParamType() = default;
    bool operator==(const ShaderParamType& t) const;

    int get_size();

private:
    SERIALIZE_DECL();
};

class VectorType:public ::FlowGraph::ParameterType
{
public:
   constexpr VectorType()
	{

	}

	bool can_cast(ParameterType* other) override;


private:
    SERIALIZE_DECL();
};

struct shader_parameter
{
	std::string name;
    ShaderParamType type;
   
    std::string to_string();

        shader_parameter() = default;
        shader_parameter(std::string str, ShaderParamType type);
	//	shader_parameter(ShaderParamType type);


    private:
        SERIALIZE_DECL();
};


struct ShaderParams:public singleton<ShaderParams>
{
    // TODO: make const
    const  VectorType VECTOR;
    const ShaderParamType FLOAT1= ShaderParamType(1,1,"float");
    const ShaderParamType FLOAT2 = ShaderParamType(1,2,"float2");
    const ShaderParamType FLOAT3 = ShaderParamType(1,3,"float3");
    const ShaderParamType FLOAT4 = ShaderParamType(1,4,"float4");
    // A texture reference (TextureAssetNode's output, SamplingNode's input)
    // -- not a numeric value, so M=2 deliberately doesn't match any FLOATn
    // (all M=1) or VectorType::can_cast's M==1 check, so the GUI won't let
    // it link to a plain float/vector port.
    const ShaderParamType TEXTURE = ShaderParamType(2,1,"uint");
    // MaterialX integer/boolean. Distinct M values (not M=1) so operator==
    // and uniform packing never confuse them with FLOAT1, which shares N=1.
    const ShaderParamType INT  = ShaderParamType(3,1,"int");
    const ShaderParamType BOOL = ShaderParamType(4,1,"bool");
};

// Converts `src` to an HLSL expression of type `dst`: splats a scalar,
// truncates with a swizzle, extends with 0/1 (w=1 for a 4th component, 0
// for the rest), and casts between float/int/bool. Same-type values pass
// through unchanged. Only numeric types (M=1 float, INT, BOOL) convert;
// anything else (TEXTURE) is returned as-is.
std::string coerce(const shader_parameter& src, const ShaderParamType& dst);
template <class T, class N>
class TemplatedParameter: public T
{

};

class MaterialGraph;
class MaterialContext;
template<class T = FlowGraph::Node>
class MaterialTNode : public T, public  GUI::Elements::FlowGraph::VisualGraph
{
      /*  bool is_vector(FlowGraph::data_types v)
        {
            return true;
        }

        int get_N(FlowGraph::data_types v)
        {
            if (v == ShaderParams::get().FLOAT1)
                return 1;

            if (v == ShaderParams::get().FLOAT2)
                return 2;

            if (v == ShaderParams::get().FLOAT3)
                return 3;

            if (v == ShaderParams::get().FLOAT4)
                return 4;

            if (v == ShaderParams::get().VECTOR)
                return 4;

            return 0;
        }*/
    protected:
        void operator()(::FlowGraph::GraphContext* c);;

        virtual  void operator()(MaterialContext*) = 0;

    public:

    /*    virtual bool can_link(FlowGraph::data_types a, FlowGraph::data_types b)
        {
            if (is_vector(a) && is_vector(b))
            {
                if (a == ShaderParams::get().VECTOR || b == ShaderParams::get().VECTOR)
                    return true;

                return get_N(a) <= get_N(b);
            }

            return a == b;
        }*/
/*
        template<class ParamType>
        TemplatedParameter<input, ParamType>::ptr get_input(int i)
        {
            T::get_input();
            
        }
      */
        virtual ~MaterialTNode()
        {}

        MaterialTNode()
        {
            T::start_if_output = true;
        }

        // Default per-node preview thumbnail (see create_node_preview_hook).
        // Node types with their own custom editor window (VectorNode,
        // ScalarNode, MaterialGraph) override this themselves and don't get
        // this default -- but can still call build_live_preview_widget()
        // directly (see TextureAssetNode::create_editor_window) to embed the same
        // live thumbnail alongside their own content.
        virtual GUI::base::ptr create_editor_window() override;

        // Null if there's no hook registered yet, this node has no
        // preview_material reachable via its owning graph, or this is a
        // graph/function container node (those never get a preview slice).
        GUI::base::ptr build_live_preview_widget();

    private:
        SERIALIZE()
        {
            SAVE_PARENT(T);
        }

};


typedef MaterialTNode<::FlowGraph::Node> MaterialNode;
typedef MaterialTNode<::FlowGraph::Graph> MaterialGraphNode;

    

	template<class T>
class MaterialNodeRegister
{
public:
    MaterialNodeRegister(std::string name)
    {
        FlowGraph::FlowSystem::get().register_node<T>(name);
	}

};


class MaterialFunction;



struct Uniform
{
	std::string name;
    ShaderParamType type;
	//  std::string shader_name;

	//FlowGraph::data_types type;

	struct _value
	{
		union
		{
			int i_value;
			float f_value;
			vector_t<vector_data_t<float,2>> f2_value;
			vector_t<vector_data_t<float,3>> f3_value;
			vector_t<vector_data_t<float,4>> f4_value;

			int raw_data[4];
		};
		_value();
	
	} value;

	Uniform();


    events::event<Uniform*> on_change;
    using ptr = std::shared_ptr<Uniform>;

    SERIALIZE_DECL();
};


struct TextureSRVParams
{
	using ptr = std::shared_ptr<TextureSRVParams>;
	
	Asset::ref asset;
	events::prop<bool> to_linear;

	
	TextureSRVParams();

	TextureSRVParams(Asset::ref&& asset, bool to_linear);
private:


    SERIALIZE_DECL();
};

struct ShaderSource
{
    std::string uniforms;
	std::string text;
	std::string function_name;
	std::vector<HAL::ShaderMacro> macros;
};
class MaterialContext : public FlowGraph::GraphContext
{
        int params = 0;

		ShaderSource voxel_shader;
		ShaderSource pixel_shader;
		ShaderSource tess_shader;
		ShaderSource preview_shader;


        std::string text;

        // Per-node preview capture (see material_preview.prism / Materials.cpp).
        // Only populated while generating preview_shader.
        //
        // Node outputs are transient here -- put() triggers send_next()
        // immediately, which pushes the value downstream then clears it
        // (parameter::send_next() in Core/FlowGraph/FlowGraph.cpp), all
        // synchronously inside put(). So a node's output.value is gone by
        // the time its operator() returns; capture_value() is called
        // directly from add_value()/create_value() instead, where the
        // value is generated, gated by capturing_node (set/restored around
        // each node's call in MaterialTNode<T>::operator()).
        bool capture_preview = false;
        int preview_slice_counter = 0;
        std::map<FlowGraph::Node*, int> node_preview_slot;
    public:
        FlowGraph::Node* capturing_node = nullptr;
        void capture_value(MaterialFunction* owner_func, const shader_parameter& val);
    private:

        std::map < MaterialFunction*, std::string > functions;
        std::vector<TextureSRVParams::ptr> textures;

        std::vector<Uniform::ptr> uniforms;
		
		std::map<Uniform::ptr, std::string> shader_parameter_uniform;
		std::map<TextureSRVParams::ptr, std::string> shader_parameter_srv;

		// TODO: tiled
		// std::map < { TextureSRVParams::ptr, shader_parameter},  shader_parameter  > shader_parameter_srv_tiled;


		
	
        std::string uniform_struct;
		int uniform_offset = 0;
        int texture_counter;
        int unordered_counter;
        MaterialGraph* graph = nullptr;

        std::string generate_uniform_struct();
    public:
		ShaderSource hit_shader;

        // Set during start(): true when the graph's opacity output is driven.
        // Informational only -- how opacity is used is universal_material's
        // TransparencySettings::mode, not this.
        bool transparent = false;

        std::vector<Uniform::ptr> uniforms_ps;
        std::vector<Uniform::ptr> uniforms_tess;

        virtual ~MaterialContext();

        using ptr = s_ptr<MaterialContext>;
        std::string get_new_param();


        virtual void add_task(FlowGraph::Node* node) override;

        void register_function(MaterialFunction* func, std::string text);

        std::vector<Uniform::ptr> get_uniforms();
        std::vector<TextureSRVParams::ptr> get_textures();

        std::string get_texture(TextureSRVParams::ptr &p);
        shader_parameter get_texture(TextureSRVParams::ptr& p, shader_parameter tc);
        shader_parameter create_value(Uniform::ptr f);

		ShaderSource get_pixel_result();
		ShaderSource get_voxel_result();
		ShaderSource get_tess_result();
		ShaderSource get_preview_result();

        void start(std::string orig_file,MaterialGraph* graph);

		void clear_parameters();

		// Slice a node was assigned in the preview results array, or -1 if the
		// graph hasn't been (re)generated with previews yet / node has no output.
		int get_preview_slot(FlowGraph::Node* node);
		int get_preview_slot_count();

        /*	virtual FlowGraph::Graph* create_graph(){
        return new MaterialGraph();
        }*/
};

class MaterialFunction : public MaterialGraphNode
{
        std::string func_call;
        std::vector<shader_parameter> outputs;
        std::vector<std::string > orig_names;
        std::vector<std::string > f_output_names;

    protected:

        virtual std::list<Node::ptr>  on_drop(my_variant value) override;


        virtual void on_finish() override;

        std::string generate_struct(std::vector<FlowGraph::Output::ptr>& parameters);


        std::string generate_input(std::vector<FlowGraph::Input::ptr>& parameters);

        std::string generate_output(std::vector<FlowGraph::Output::ptr>& parameters);
        std::string text;

        void operator()(MaterialContext* mat_context) override;



    public:
        std::string func_name;
        MaterialFunction();

     
		static ptr create_default() {
			return std::shared_ptr<MaterialFunction>(new MaterialFunction());
		}
        virtual ~MaterialFunction();
        shader_parameter add_value(const ShaderParamType& type, std::string s);

        shader_parameter add_value(const ShaderParamType& type);

        void add_function(std::string s);

    private:
        SERIALIZE_DECL();

};

class MaterialGraph : public MaterialFunction
{
        FlowGraph::Input::ptr position;
        FlowGraph::Input::ptr texcoord;



        FlowGraph::Output::ptr i_base_color;
        FlowGraph::Output::ptr i_metallic;
     //   FlowGraph::Output::ptr i_specular;
        FlowGraph::Output::ptr i_roughness;
        FlowGraph::Output::ptr i_emissive;
        FlowGraph::Output::ptr i_normal;
        FlowGraph::Output::ptr i_tess_displacement;
        FlowGraph::Output::ptr i_glow;
        // Registered after i_glow so they append to the end of the generated
        // COMPILED_FUNC output list (keeps existing output order stable).
        // Transparency, in MaterialX's vocabulary. The members keep their original
        // names (they are the serialization keys); the ports and getters are named
        // after MaterialX: i_refraction is "ior", i_transmission "transmission
        // weight", i_absorption_distance "transmission depth". thickness is 0 for a
        // thin-walled surface and positive for a solid one (MaterialX thin_walled).
        FlowGraph::Output::ptr i_opacity;
        FlowGraph::Output::ptr i_refraction;
        FlowGraph::Output::ptr i_thickness;
        FlowGraph::Output::ptr i_transmission;
        FlowGraph::Output::ptr i_absorption_distance;
        // Clearcoat lobe (shading model CLEARCOAT, see common/shading_model.hlsl).
        // Not serialized as members: graphs saved before these existed have no
        // such ports, so after loading they are looked up by name and added when
        // missing (restore_coat_outputs), which keeps the saved format unchanged.
        FlowGraph::Output::ptr i_coat;
        FlowGraph::Output::ptr i_coat_roughness;
        // Sheen lobe (shading model SHEEN); same load-time restoration as the coat.
        FlowGraph::Output::ptr i_sheen;
        FlowGraph::Output::ptr i_sheen_roughness;
        // Anisotropic specular (shading model ANISOTROPIC): strength, and the
        // tangent's rotation about the normal in turns (0..1).
        FlowGraph::Output::ptr i_anisotropy;
        FlowGraph::Output::ptr i_anisotropy_rotation;
        // Subsurface scattering (shading model SUBSURFACE): weight, the per-channel
        // mean free path and a scale on it, in scene units.
        FlowGraph::Output::ptr i_sss_weight;
        FlowGraph::Output::ptr i_sss_radius;
        FlowGraph::Output::ptr i_sss_scale;
        // How far the sheen colour follows the base colour: 0 white, 1 tinted like it.
        // Registered last so graphs saved before it existed gain it at the same position.
        FlowGraph::Output::ptr i_sheen_tint;
        // Colour of transmitted light / what a solid absorbs to over the depth.
        // Negative (the default) means "use the base colour", which is what graphs
        // saved before this output existed did.
        FlowGraph::Output::ptr i_transmission_color;
        // Where opacity cuts out (UsdPreviewSurface's opacityThreshold, glTF's
        // alpha cutoff). Left unwired it is 0.5, the old fixed cutout. Wired to a
        // constant 0 the material is blended instead: see
        // universal_material::resolve_transparency_mode.
        FlowGraph::Output::ptr i_opacity_threshold;
        // Thin-film interference on the specular layer (shading model THINFILM):
        // film thickness in nanometres (0 = none) and its index of refraction.
        FlowGraph::Output::ptr i_thin_film_thickness;
        FlowGraph::Output::ptr i_thin_film_ior;

        void set_translucent_defaults();
        void restore_coat_outputs();

    public:
        using ptr = s_ptr<MaterialGraph>;

        // The owning material (set by universal_material); used to build a live
        // preview on the graph-output node.
        Asset* preview_material = nullptr;
        // Filled by the app layer (which can build a preview widget above the
        // Materials module — Materials can't import the renderer without a cycle).
        static inline std::function<GUI::base::ptr(std::shared_ptr<Asset>)> create_preview_hook;
        // Same idea, per node: builds the small live-value thumbnail shown on
        // graph nodes that don't already have a custom editor window (see
        // MaterialTNode<T>::create_editor_window below).
        static inline std::function<GUI::base::ptr(std::shared_ptr<Asset>, ::FlowGraph::Node*)> create_node_preview_hook;

        MaterialGraph();
        virtual ~MaterialGraph();
        virtual GUI::base::ptr create_editor_window() override;
        FlowGraph::Input::ptr get_texcoord();
        FlowGraph::Input::ptr get_position();

        FlowGraph::Output::ptr get_base_color();

        FlowGraph::Output::ptr get_mettalic();
    //    FlowGraph::Output::ptr get_specular();
        FlowGraph::Output::ptr get_normals();

        FlowGraph::Output::ptr get_glow();
           FlowGraph::Output::ptr get_roughness();
    FlowGraph::Output::ptr get_tess_displacement();
        FlowGraph::Output::ptr get_opacity();
        FlowGraph::Output::ptr get_ior();
        FlowGraph::Output::ptr get_thickness();
        FlowGraph::Output::ptr get_transmission_weight();
        FlowGraph::Output::ptr get_transmission_color();
        FlowGraph::Output::ptr get_transmission_depth();
        FlowGraph::Output::ptr get_opacity_threshold();
        FlowGraph::Output::ptr get_thin_film_thickness();
        FlowGraph::Output::ptr get_thin_film_ior();
        FlowGraph::Output::ptr get_coat();
        FlowGraph::Output::ptr get_coat_roughness();
        FlowGraph::Output::ptr get_sheen();
        FlowGraph::Output::ptr get_sheen_roughness();
        FlowGraph::Output::ptr get_anisotropy();
        FlowGraph::Output::ptr get_anisotropy_rotation();
        FlowGraph::Output::ptr get_subsurface_weight();
        FlowGraph::Output::ptr get_subsurface_radius();
        FlowGraph::Output::ptr get_subsurface_scale();
        FlowGraph::Output::ptr get_sheen_tint();
        void set_translucent_outputs_enabled(bool enabled);
        void set_coat_outputs_enabled(bool enabled);
        virtual void start(MaterialContext* context);
    private:
        SERIALIZE_DECL();

};

// Holds a texture asset reference and exposes it (as a ShaderParams::TEXTURE
// value) for SamplingNode to sample. Split out from what used to be a single
// TextureNode so a texture can be referenced once and sampled multiple ways
// (different tc, different sampling nodes) without re-picking the asset each
// time, and so the asset preview (the raw texture) is separate from a
// sampled node's live computed-value preview.
class TextureAssetNode : public MaterialNode, public AssetHolder
{
        FlowGraph::Output::ptr o_texture;

        TextureAssetNode();
        TextureSRVParams::ptr texture_info;
    public:
        using ptr = s_ptr<TextureAssetNode>;

        TextureAssetNode(TextureAsset::ptr _Asset, bool to_linear = false);
        virtual ~TextureAssetNode();
        void operator()(MaterialContext* context) override;

        // Phase 5.19 (RTX blocker search): lets a caller that already knows
        // this is the texture feeding some output (see
        // universal_material::find_opacity_texture) ask MaterialContext for
        // its already-assigned bindless index, without re-walking the graph.
        TextureSRVParams::ptr get_texture_info() const { return texture_info; }

        // Raw 2D texture preview -- unlike a sampled node's live
        // computed-value preview, this asset has no "value" of its own to
        // run through the shader/preview PSO.
        virtual GUI::base::ptr create_editor_window();
    private:
        SERIALIZE_DECL();

};

// Samples a texture (from an upstream TextureAssetNode) at a given tc.
// Used to be TextureNode, with the texture asset reference baked in
// directly instead of taken as an input -- see TextureAssetNode's comment.
class SamplingNode : public MaterialNode
{
        FlowGraph::Input::ptr i_tc, i_texture;
        FlowGraph::Output::ptr o_vec4, o_r, o_g, o_b, o_a;

    public:
        using ptr = s_ptr<SamplingNode>;

        SamplingNode();
        virtual ~SamplingNode();
        void operator()(MaterialContext* context) override;

        // Phase 5.19 (RTX blocker search): the "texture" input, so a caller
        // walking the graph backward from e.g. get_opacity() can follow one
        // more hop to find the TextureAssetNode actually driving it (see
        // universal_material::find_opacity_texture).
        FlowGraph::Input::ptr get_texture_input() const { return i_texture; }

             	static ptr create_default() {
			return std::make_shared<SamplingNode>();
		}
    private:
        SERIALIZE_DECL();

};

// Convenience for callers that just want to sample a texture asset at the
// graph's own texcoord input -- the common case for procedurally-built
// graphs (mesh import, asset-explorer "create material from textures").
// Builds and registers both nodes and wires TextureAssetNode -> SamplingNode
// -> graph texcoord; returns the SamplingNode so callers can still link
// individual output channels (o_r/o_g/... for packed maps).
SamplingNode::ptr make_sampling_node(MaterialGraph* graph, TextureAsset::ptr asset, bool to_linear = false);

class PowerNode : public MaterialNode
{
        FlowGraph::Input::ptr i_vec, i_power;
        FlowGraph::Output::ptr o_value;
     PowerNode();
    public:
        using ptr = s_ptr<PowerNode>;

       
		static ptr create_default() {
			return std::shared_ptr<PowerNode>(new PowerNode());
		}
        void operator()(MaterialContext*) override;
    private:
        SERIALIZE_DECL();

};


class VectorNode : public MaterialNode
{
        FlowGraph::Output::ptr o_value;
        Uniform::ptr uniform;

        VectorNode();
    public:
        using ptr = s_ptr<VectorNode>;

        VectorNode(vec4 value);
        vec4 get_value() const { return uniform->value.f4_value; }
             	static ptr create_default() {
			return std::make_shared<VectorNode>(vec4(1,1,1,1));
		}
        void operator()(MaterialContext* c) override;

        virtual GUI::base::ptr create_editor_window()override;
    private:
        SERIALIZE_DECL();

};

class ScalarNode : public MaterialNode
{
        FlowGraph::Output::ptr o_value;
        Uniform::ptr uniform;

        ScalarNode() = default;
    public:
        using ptr = s_ptr<ScalarNode>;

        ScalarNode(float value);
        float get_value() const { return uniform->value.f_value; }
               	static ptr create_default() {
			return std::make_shared<ScalarNode>(1.0f);
		}
        void operator()(MaterialContext* c) override;

        virtual GUI::base::ptr create_editor_window()override;
    private:
        SERIALIZE_DECL();

};
class SumNode : public MaterialNode
{
        FlowGraph::Input::ptr i_vec, i_power;
        FlowGraph::Output::ptr o_value;
    public:
        using ptr = s_ptr<SumNode>;

        SumNode();
             	static ptr create_default() {
			return std::make_shared<SumNode>();
		}
        void operator()(MaterialContext*);
    private:
        SERIALIZE_DECL();

};

class MulNode : public MaterialNode
{
        FlowGraph::Input::ptr i_vec, i_power;
        FlowGraph::Output::ptr o_value;
    public:
        using ptr = s_ptr<MulNode>;

        MulNode();
                              	static ptr create_default() {
			return std::make_shared<MulNode>();
		}
        void operator()(MaterialContext* c) override;
    private:
        SERIALIZE_DECL();

};

// Reconstructs Z for a 2-channel (BC5/R8G8-encoded) tangent-space normal map
// -- such maps only store X/Y since Z is always the larger, positive,
// reconstructible component. Inserted automatically by AssimpLoader when the
// imported normal texture's format is detected as 2-channel; also available
// by hand in the material editor's node picker (REGISTER_MATERIAL_NODE below).
class ReconstructNormalZNode : public MaterialNode
{
        FlowGraph::Input::ptr i_r, i_g;
        FlowGraph::Output::ptr o_normal;
    public:
        using ptr = s_ptr<ReconstructNormalZNode>;

        ReconstructNormalZNode();
             	static ptr create_default() {
			return std::make_shared<ReconstructNormalZNode>();
		}
        void operator()(MaterialContext* c) override;
    private:
        SERIALIZE_DECL();

};

} // end export: Clang rejects out-of-class member definitions inside `export { }`

template <class T>
void MaterialTNode<T>::operator()(::FlowGraph::GraphContext* c)
{
    auto* mat_context = static_cast<MaterialContext*>(c);

    // Marks this as the "currently executing" leaf node so add_value()/
    // create_value() can attribute generated values to it (see
    // MaterialContext::capturing_node). Save/restore so nested
    // MaterialFunction traversal nests correctly; skip container nodes
    // themselves -- only leaf nodes represent a single computed value.
    FlowGraph::Node* prev_capturing = mat_context->capturing_node;
    if (!dynamic_cast<::FlowGraph::Graph*>(this))
        mat_context->capturing_node = this;

    (*this)(mat_context);

    mat_context->capturing_node = prev_capturing;
}

template <class T>
GUI::base::ptr MaterialTNode<T>::create_editor_window()
{
    return build_live_preview_widget();
}

template <class T>
GUI::base::ptr MaterialTNode<T>::build_live_preview_widget()
{
    // Graph/function container nodes (MaterialGraph, MaterialFunction) never
    // get a preview slice -- capture_value() skips them (see
    // MaterialTNode<T>::operator()) since their "outputs" are boundary pins,
    // not a single computed value. Bail out before building an empty widget.
    if (dynamic_cast<::FlowGraph::Graph*>(this))
        return nullptr;

    if (!MaterialGraph::create_node_preview_hook)
        return nullptr;

    // Walk up to the owning MaterialGraph (nodes inside a nested
    // MaterialFunction have that function as their immediate owner, not the
    // root graph) to reach preview_material.
    ::FlowGraph::Graph* cur = this->get_graph();
    while (cur)
    {
        if (auto* g = dynamic_cast<MaterialGraph*>(cur))
        {
            if (!g->preview_material)
                return nullptr;
            return MaterialGraph::create_node_preview_hook(g->preview_material->get_ptr<Asset>(), this);
        }
        cur = cur->get_graph();
    }
    return nullptr;
}

export {   // reopened for the classes that follow

class SpecToMetNode : public MaterialNode
{
	struct {
		FlowGraph::Input::ptr albedo;
		FlowGraph::Input::ptr specular;
	} inputs;

	struct {
		FlowGraph::Output::ptr albedo;
		FlowGraph::Output::ptr metallic;
	} outputs;



//	Uniform::ptr uniform;

	//SpecToMetNode() = default;
public:
	using ptr = s_ptr<SpecToMetNode>;

	SpecToMetNode();

     	static ptr create_default() {
			return std::make_shared<SpecToMetNode>();
		}

	void operator()(MaterialContext* c) override;

	//virtual GUI::base::ptr create_editor_window()override;
private:
    SERIALIZE_DECL();

};                                    
class TiledTextureNode : public MaterialNode, public AssetHolder
{

        FlowGraph::Input::ptr i_tc;
        FlowGraph::Output::ptr o_vec4, o_r, o_g, o_b, o_a;
     //   TiledTexture::ref asset;
        TiledTextureNode();
    public:
        using ptr = s_ptr<TiledTextureNode>;

    //    TiledTextureNode(TiledTexture::ptr _Asset);
        virtual ~TiledTextureNode();
        void operator()(MaterialContext* context) override;
        /* virtual bool test_start()
        {
        if (!i_tc->has_input() && !i_tc->has_value())
        {
        shader_parameter input;
        input.name = "input.tc";
        input.type = ShaderParams::get().FLOAT2;
        i_tc->put(input);
        return false;
        }

        else
        return Node::test_start();
        }*/
    private:
        SERIALIZE_DECL();

};
       
}
