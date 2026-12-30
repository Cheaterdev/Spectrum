export module Graphics:SMAA;

import FrameGraph;
import HAL;
import :FrameGraphContext;
import :Texture;
import Generated.Post.AA.Passes;

export class SMAA
{
	HAL::Texture::ptr area_tex;
	HAL::Texture::ptr search_tex;

	// setup() is generated (smaa.prism's own [SetupCondition]) -- render only.
	Passes::Post::AA::SMAA::render_func_type smaa_render;

public:
	// Default constructor: loads the SMAA lookup textures from disk and
	// initialises the render function member.
	// Defined in SMAA.cpp so the EngineAsset declarations stay out of the interface.
	SMAA();

	// Template constructor: wires the render func onto the smaa pass
	// of any pipeline that exposes a 'smaa' member of type Passes::Post::AA::SMAA.
	// Delegates to SMAA() so the textures and function members are ready.
	template<typename TPipeline>
	explicit SMAA(TPipeline& pipeline) : SMAA()
	{
		pipeline.sMAA.render_func = smaa_render;
	}
};
