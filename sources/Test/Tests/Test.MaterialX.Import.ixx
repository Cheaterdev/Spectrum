export module Test.MaterialX.Import;

#define TEST_MODULE_ID MaterialXImport

export import Test.Framework;
export import Test.HAL.TextureUtils;

import Core;
import HAL;
import RenderSystem;
import Graphics;

// The .mtlx importer and the material previews. The category's setup is in Test.MaterialX.ixx.

#include "Test.MaterialX.Helpers.h"

export namespace Test
{
	// The importer reads a .mtlx file and registers a material asset for it.
	TEST(MaterialX.GPU, SampleFile)
	{
		ensure_library();

		auto sample = to_path(L"materialx/samples/checker_standard_surface.mtlx");
		ASSERT_EQ(size_t(1), MaterialXLibrary::get().import_file(sample));
	}

	namespace mx_import
	{
		using Graphs = std::vector<std::pair<std::string, MaterialGraph::ptr>>;

		// A preview is drawn on the render thread, which does not wait for shaders: while a pipeline
		// compiles, update_preview draws nothing and asks to be called again (defer_preview).
		template<class Asset>
		void update_preview_when_ready(Asset& asset, HAL::Texture::ptr preview)
		{
			const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);

			do
			{
				AssetRenderer::take_deferred();
				asset.update_preview(preview);

				if (!AssetRenderer::take_deferred())
					return;

				std::this_thread::sleep_for(std::chrono::milliseconds(50));
			} while (std::chrono::steady_clock::now() < deadline);

			throw Test::TestFailure("the preview never became ready");
		}

		// Writes the document to a scratch file (textures are named by absolute
		// path, so the location doesn't matter) and builds its graphs.
		inline Graphs build(const std::string& body)
		{
			ensure_library();

			static int counter = 0;
			auto dir = std::filesystem::temp_directory_path() / "spectrum_mx_tests";
			std::filesystem::create_directories(dir);
			auto file = dir / ("case_" + std::to_string(counter++) + ".mtlx");

			{
				std::ofstream out(file, std::ios::binary);
				out << "<?xml version=\"1.0\"?>\n<materialx version=\"1.39\">\n" << body << "\n</materialx>\n";
			}

			return MaterialXLibrary::get().build_graphs(file);
		}

		// A surface shader node plus the material that uses it.
		inline std::string surface(const std::string& category, const std::string& inputs, const std::string& extra_nodes = "")
		{
			return extra_nodes +
				"<" + category + " name=\"shader\" type=\"surfaceshader\">\n" + inputs + "\n</" + category + ">\n"
				"<surfacematerial name=\"mat\" type=\"material\"><input name=\"surfaceshader\" type=\"surfaceshader\" nodename=\"shader\" /></surfacematerial>";
		}

		inline ::FlowGraph::Node* source(const ::FlowGraph::Parameter::ptr& port)
		{
			if (!port || port->input_connections.empty())
				return nullptr;

			return (*port->input_connections.begin())->from->owner;
		}

		template<class T>
		T* source_as(const ::FlowGraph::Parameter::ptr& port)
		{
			return dynamic_cast<T*>(source(port));
		}

		inline std::string close(const std::vector<float>& got, const std::vector<float>& want)
		{
			if (got.size() != want.size())
				return "size " + std::to_string(got.size()) + " != " + std::to_string(want.size());

			for (size_t i = 0; i < got.size(); i++)
				if (std::abs(got[i] - want[i]) > 1e-5f)
					return "component " + std::to_string(i) + ": " + std::to_string(got[i]) + " != " + std::to_string(want[i]);

			return {};
		}

		inline std::vector<float> value_of(VectorNode* node) { auto v = node->get_value(); return { v.x, v.y, v.z, v.w }; }

		// Constant-only inputs: the graph outputs come out as the folded values.
		inline void check_constants(const Graphs& graphs, std::vector<float> base_color, float metallic, float roughness)
		{
			ASSERT_EQ(size_t(1), graphs.size());
			auto& g = graphs[0].second;

			auto* base = source_as<VectorNode>(g->get_base_color());
			auto* met  = source_as<ScalarNode>(g->get_mettalic());
			auto* rough = source_as<ScalarNode>(g->get_roughness());
			ASSERT_TRUE(base && met && rough);

			ASSERT_EQ(std::string(), close(value_of(base), base_color));
			ASSERT_EQ(std::string(), close({ met->get_value() }, { metallic }));
			ASSERT_EQ(std::string(), close({ rough->get_value() }, { roughness }));
		}
	}

	TEST(MaterialX.GPU, StandardSurfaceConstants)
	{
		using namespace mx_import;

		auto graphs = build(surface("standard_surface",
			R"(<input name="base" type="float" value="0.5" />
			   <input name="base_color" type="color3" value="0.2, 0.4, 0.6" />
			   <input name="metalness" type="float" value="0.7" />
			   <input name="specular_roughness" type="float" value="0.35" />)"));

		// base * base_color is folded into one constant, alpha 1.
		check_constants(graphs, { 0.1f, 0.2f, 0.3f, 1.0f }, 0.7f, 0.35f);
		ASSERT_EQ(std::string("mat"), graphs[0].first);

		// A default-valued emission, opacity and normal leave their outputs unwired.
		auto& g = graphs[0].second;
		ASSERT_TRUE(source(g->get_glow()) == nullptr);
		ASSERT_TRUE(source(g->get_opacity()) == nullptr);
		ASSERT_TRUE(source(g->get_normals()) == nullptr);
	}

	// Parameters the file leaves out take the shader's own defaults, which
	// standard_surface inherits from a versioned parent nodedef.
	TEST(MaterialX.GPU, ShaderDefaults)
	{
		using namespace mx_import;

		check_constants(build(surface("standard_surface", "")), { 0.8f, 0.8f, 0.8f, 1.0f }, 0.0f, 0.2f);
	}

	TEST(MaterialX.GPU, EmissionAndOpacity)
	{
		using namespace mx_import;

		auto graphs = build(surface("standard_surface",
			R"(<input name="emission" type="float" value="2.0" />
			   <input name="emission_color" type="color3" value="1.0, 0.5, 0.0" />
			   <input name="opacity" type="color3" value="0.5, 0.5, 0.5" />)"));

		ASSERT_EQ(size_t(1), graphs.size());
		auto& g = graphs[0].second;

		auto* glow = source_as<VectorNode>(g->get_glow());
		auto* opacity = source_as<ScalarNode>(g->get_opacity());
		ASSERT_TRUE(glow && opacity);

		ASSERT_EQ(std::string(), close(value_of(glow), { 2.0f, 1.0f, 0.0f, 1.0f }));
		ASSERT_EQ(std::string(), close({ opacity->get_value() }, { 0.5f }));
	}

	// Coat and sheen map to the graph's lobe outputs; a material gets one shading
	// model, so the coat wins when both are set.
	TEST(MaterialX.GPU, CoatAndSheen)
	{
		using namespace mx_import;

		auto coated = build(surface("standard_surface",
			R"(<input name="coat" type="float" value="0.7" />
			   <input name="coat_roughness" type="float" value="0.15" />)"));
		ASSERT_EQ(size_t(1), coated.size());
		auto& c = coated[0].second;
		ASSERT_EQ(std::string(), close({ source_as<ScalarNode>(c->get_coat())->get_value() }, { 0.7f }));
		ASSERT_EQ(std::string(), close({ source_as<ScalarNode>(c->get_coat_roughness())->get_value() }, { 0.15f }));
		ASSERT_TRUE(source(c->get_sheen()) == nullptr);

		auto cloth = build(surface("standard_surface",
			R"(<input name="sheen" type="float" value="0.9" />
			   <input name="sheen_roughness" type="float" value="0.35" />)"));
		ASSERT_EQ(size_t(1), cloth.size());
		auto& s = cloth[0].second;
		ASSERT_EQ(std::string(), close({ source_as<ScalarNode>(s->get_sheen())->get_value() }, { 0.9f }));
		ASSERT_EQ(std::string(), close({ source_as<ScalarNode>(s->get_sheen_roughness())->get_value() }, { 0.35f }));
		ASSERT_TRUE(source(s->get_coat()) == nullptr);

		// gltf_pbr's sheen is a colour: its strongest component becomes the weight.
		auto gltf = build(surface("gltf_pbr",
			R"(<input name="sheen_color" type="color3" value="0.2, 0.5, 0.1" />
			   <input name="sheen_roughness" type="float" value="0.6" />)"));
		ASSERT_EQ(size_t(1), gltf.size());
		ASSERT_EQ(std::string(), close({ source_as<ScalarNode>(gltf[0].second->get_sheen())->get_value() }, { 0.5f }));

		// The sheen colour's saturation becomes the tint: white is untinted,
		// a saturated colour follows the base colour. (0.5 - 0.1) / 0.5 = 0.8.
		ASSERT_EQ(std::string(), close({ source_as<ScalarNode>(gltf[0].second->get_sheen_tint())->get_value() }, { 0.8f }));

		auto white_sheen = build(surface("standard_surface",
			R"(<input name="sheen" type="float" value="1.0" />
			   <input name="sheen_color" type="color3" value="0.9, 0.9, 0.9" />)"));
		ASSERT_EQ(size_t(1), white_sheen.size());
		ASSERT_EQ(std::string(), close({ source_as<ScalarNode>(white_sheen[0].second->get_sheen_tint())->get_value() }, { 0.0f }));

		auto both = build(surface("standard_surface",
			R"(<input name="coat" type="float" value="1.0" />
			   <input name="sheen" type="float" value="1.0" />)"));
		ASSERT_EQ(size_t(1), both.size());
		ASSERT_TRUE(source(both[0].second->get_coat()) != nullptr);
		ASSERT_TRUE(source(both[0].second->get_sheen()) == nullptr);
	}

	TEST(MaterialX.GPU, Subsurface)
	{
		using namespace mx_import;

		auto skin = build(surface("standard_surface",
			R"(<input name="subsurface" type="float" value="1.0" />
			   <input name="subsurface_radius" type="color3" value="1.0, 0.35, 0.2" />
			   <input name="subsurface_scale" type="float" value="0.05" />)"));
		ASSERT_EQ(size_t(1), skin.size());
		auto& g = skin[0].second;
		ASSERT_EQ(std::string(), close({ source_as<ScalarNode>(g->get_subsurface_weight())->get_value() }, { 1.0f }));
		ASSERT_EQ(std::string(), close({ source_as<ScalarNode>(g->get_subsurface_scale())->get_value() }, { 0.05f }));
		auto v = source_as<VectorNode>(g->get_subsurface_radius())->get_value();
		ASSERT_EQ(std::string(), close({ v.x, v.y, v.z }, { 1.0f, 0.35f, 0.2f }));

		// standard_surface defaults subsurface_color to white; at weight 1 that must not replace an
		// authored base colour (the skin sample came out white).
		auto tinted = build(surface("standard_surface",
			R"(<input name="base_color" type="color3" value="0.8, 0.55, 0.45" />
			   <input name="subsurface" type="float" value="1.0" />)"));
		ASSERT_EQ(size_t(1), tinted.size());
		ASSERT_EQ(std::string(), close(value_of(source_as<VectorNode>(tinted[0].second->get_base_color())), { 0.8f, 0.55f, 0.45f, 1.0f }));

		// An authored subsurface_color does take over the base colour at weight 1.
		auto authored = build(surface("standard_surface",
			R"(<input name="base_color" type="color3" value="0.8, 0.55, 0.45" />
			   <input name="subsurface" type="float" value="1.0" />
			   <input name="subsurface_color" type="color3" value="0.2, 0.4, 0.6" />)"));
		ASSERT_EQ(size_t(1), authored.size());
		ASSERT_EQ(std::string(), close(value_of(source_as<VectorNode>(authored[0].second->get_base_color())), { 0.2f, 0.4f, 0.6f, 1.0f }));

		// Lowest priority of the shading models.
		auto anisotropic = build(surface("standard_surface",
			R"(<input name="specular_anisotropy" type="float" value="0.7" />
			   <input name="subsurface" type="float" value="1.0" />)"));
		ASSERT_EQ(size_t(1), anisotropic.size());
		ASSERT_TRUE(source(anisotropic[0].second->get_anisotropy()) != nullptr);
		ASSERT_TRUE(source(anisotropic[0].second->get_subsurface_weight()) == nullptr);

		// No subsurface weight, nothing wired.
		auto plain = build(surface("standard_surface", ""));
		ASSERT_EQ(size_t(1), plain.size());
		ASSERT_TRUE(source(plain[0].second->get_subsurface_weight()) == nullptr);
	}

	// Transmission maps onto the graph's transparency outputs, in MaterialX's own
	// names. A wired transmission weight is what makes the material translucent.
	TEST(MaterialX.GPU, Transmission)
	{
		using namespace mx_import;

		auto glass = build(surface("standard_surface",
			R"(<input name="transmission" type="float" value="0.8" />
			   <input name="transmission_color" type="color3" value="0.9, 0.95, 1.0" />
			   <input name="transmission_depth" type="float" value="0.4" />
			   <input name="specular_IOR" type="float" value="1.33" />)"));
		ASSERT_EQ(size_t(1), glass.size());
		auto& g = glass[0].second;
		ASSERT_EQ(std::string(), close({ source_as<ScalarNode>(g->get_transmission_weight())->get_value() }, { 0.8f }));
		ASSERT_EQ(std::string(), close({ source_as<ScalarNode>(g->get_ior())->get_value() }, { 1.33f }));
		ASSERT_EQ(std::string(), close({ source_as<ScalarNode>(g->get_transmission_depth())->get_value() }, { 0.4f }));
		auto tint = source_as<VectorNode>(g->get_transmission_color())->get_value();
		ASSERT_EQ(std::string(), close({ tint.x, tint.y, tint.z }, { 0.9f, 0.95f, 1.0f }));
		// thin_walled defaults to false: a solid volume, which the graph expresses as thickness > 0.
		ASSERT_TRUE(source(g->get_thickness()) != nullptr);

		auto thin = build(surface("standard_surface",
			R"(<input name="transmission" type="float" value="1.0" />
			   <input name="thin_walled" type="boolean" value="true" />)"));
		ASSERT_EQ(size_t(1), thin.size());
		ASSERT_TRUE(source(thin[0].second->get_transmission_weight()) != nullptr);
		ASSERT_TRUE(source(thin[0].second->get_thickness()) == nullptr);

		auto openpbr = build(surface("open_pbr_surface",
			R"(<input name="transmission_weight" type="float" value="0.6" />
			   <input name="specular_ior" type="float" value="1.45" />)"));
		ASSERT_EQ(size_t(1), openpbr.size());
		ASSERT_EQ(std::string(), close({ source_as<ScalarNode>(openpbr[0].second->get_transmission_weight())->get_value() }, { 0.6f }));
		ASSERT_EQ(std::string(), close({ source_as<ScalarNode>(openpbr[0].second->get_ior())->get_value() }, { 1.45f }));

		auto gltf = build(surface("gltf_pbr",
			R"(<input name="transmission" type="float" value="0.5" />
			   <input name="thickness" type="float" value="0.2" />
			   <input name="attenuation_distance" type="float" value="2.0" />)"));
		ASSERT_EQ(size_t(1), gltf.size());
		ASSERT_EQ(std::string(), close({ source_as<ScalarNode>(gltf[0].second->get_thickness())->get_value() }, { 0.2f }));
		ASSERT_EQ(std::string(), close({ source_as<ScalarNode>(gltf[0].second->get_transmission_depth())->get_value() }, { 2.0f }));

		// No transmission: the material stays opaque.
		auto opaque = build(surface("standard_surface", ""));
		ASSERT_EQ(size_t(1), opaque.size());
		ASSERT_TRUE(source(opaque[0].second->get_transmission_weight()) == nullptr);
		ASSERT_TRUE(source(opaque[0].second->get_ior()) == nullptr);
	}

	// The material preview's lighting: a mirror-like metal is lit by the baked sky
	// (ambient and reflection), not just by the sun's highlight. Rendering a bright and
	// a black metal must differ over a large part of the frame; with the sun alone they
	// differ only in the highlight.
	TEST(MaterialX.GPU, PreviewSkyLight)
	{
		using namespace mx_import;

		if (!AssetRenderer::is_good())
			throw Test::TestSkipped("this backend has no asset renderer");

		auto render = [&](const std::string& base_color)
		{
			auto graphs = build(surface("standard_surface",
				"<input name=\"metalness\" type=\"float\" value=\"1.0\" />"
				"<input name=\"specular_roughness\" type=\"float\" value=\"0.2\" />"
				"<input name=\"base_color\" type=\"color3\" value=\"" + base_color + "\" />"));

			if (graphs.size() != 1)
				throw Test::TestFailure("import produced " + std::to_string(graphs.size()) + " graphs");

			auto* material = new Materials::UniversalMaterial(graphs[0].second);
			material->register_new(L"preview_sky_light");

			HAL::Texture::ptr preview(new HAL::Texture(RenderSystem::get().get_device(),
				HAL::ResourceDesc::tex2d(HAL::Format::R32G32B32A32_FLOAT, { 256, 256 }, 1, 0,
					HAL::ResFlags::ShaderResource | HAL::ResFlags::RenderTarget | HAL::ResFlags::UnorderedAccess)));

			update_preview_when_ready(*material->get_ptr<MaterialAsset>(), preview);

			auto data = readback_texture(preview->resource.get());
			auto& mip = data->array[0]->mips[0];
			std::vector<float> luminance(256 * 256);

			for (uint y = 0; y < 256; y++)
				for (uint x = 0; x < 256; x++)
				{
					auto px = reinterpret_cast<const float*>(mip->data.data() + (size_t)y * mip->width_stride) + x * 4;
					luminance[y * 256 + x] = 0.2126f * px[0] + 0.7152f * px[1] + 0.0722f * px[2];
				}

			return luminance;
		};

		auto bright = render("0.9, 0.9, 0.9");
		auto black  = render("0.0, 0.0, 0.0");

		size_t differing = 0;

		for (size_t i = 0; i < bright.size(); i++)
			if (std::abs(bright[i] - black[i]) > 0.1f)
				differing++;

		const float fraction = float(differing) / float(bright.size());

		// Measured: about 26% with the sky lighting the metal, 10% (the sun highlight and its
		// upscaling halo) with the sky switched off.
		if (fraction < 0.18f)
			throw Test::TestFailure("only " + std::to_string(fraction * 100) + "% of the preview differs between a bright and a black metal");
	}

	// The preview runs the subsurface blur: a material with subsurface scattering must
	// not render like the same material without it (the blur softens the terminator and
	// shadow edges of its diffuse light).
	TEST(MaterialX.GPU, PreviewSubsurface)
	{
		using namespace mx_import;

		if (!AssetRenderer::is_good())
			throw Test::TestSkipped("this backend has no asset renderer");

		auto render = [&](const std::string& subsurface)
		{
			auto graphs = build(surface("standard_surface",
				"<input name=\"base_color\" type=\"color3\" value=\"0.8, 0.5, 0.4\" />"
				"<input name=\"subsurface\" type=\"float\" value=\"" + subsurface + "\" />"
				"<input name=\"subsurface_radius\" type=\"color3\" value=\"1.0, 0.4, 0.2\" />"
				"<input name=\"subsurface_scale\" type=\"float\" value=\"0.3\" />"
				"<input name=\"subsurface_color\" type=\"color3\" value=\"0.8, 0.5, 0.4\" />"));   // the base colour: only the blur differs

			if (graphs.size() != 1)
				throw Test::TestFailure("import produced " + std::to_string(graphs.size()) + " graphs");

			auto* material = new Materials::UniversalMaterial(graphs[0].second);
			material->register_new(L"preview_subsurface");

			HAL::Texture::ptr preview(new HAL::Texture(RenderSystem::get().get_device(),
				HAL::ResourceDesc::tex2d(HAL::Format::R32G32B32A32_FLOAT, { 256, 256 }, 1, 0,
					HAL::ResFlags::ShaderResource | HAL::ResFlags::RenderTarget | HAL::ResFlags::UnorderedAccess)));

			update_preview_when_ready(*material->get_ptr<MaterialAsset>(), preview);

			auto data = readback_texture(preview->resource.get());
			auto& mip = data->array[0]->mips[0];
			std::vector<float> luminance(256 * 256);

			for (uint y = 0; y < 256; y++)
				for (uint x = 0; x < 256; x++)
				{
					auto px = reinterpret_cast<const float*>(mip->data.data() + (size_t)y * mip->width_stride) + x * 4;
					luminance[y * 256 + x] = 0.2126f * px[0] + 0.7152f * px[1] + 0.0722f * px[2];
				}

			return luminance;
		};

		auto scattering = render("1.0");
		auto plain      = render("0.0");

		size_t differing = 0;

		for (size_t i = 0; i < plain.size(); i++)
			if (std::abs(scattering[i] - plain[i]) > 0.01f)
				differing++;

		const float fraction = float(differing) / float(plain.size());

		// Measured: about 14% of the frame differs with the blur, 0.002% (rounding) without it.
		if (fraction < 0.05f)
			throw Test::TestFailure("only " + std::to_string(fraction * 100) + "% of the preview differs with subsurface scattering on");
	}

	namespace preview_detail
	{
		// A material imported from standard_surface inputs, ready to draw.
		inline MaterialAsset::ptr make_material(const std::string& inputs)
		{
			using namespace mx_import;

			auto graphs = build(surface("standard_surface", inputs));

			if (graphs.size() != 1)
				throw Test::TestFailure("import produced " + std::to_string(graphs.size()) + " graphs");

			auto* material = new Materials::UniversalMaterial(graphs[0].second);
			material->register_new(L"preview_settings_test");
			return material->get_ptr<MaterialAsset>();
		}

		// Luminance of a 256x256 render of the material through the editor's preview renderer.
		inline std::vector<float> render(SceneTextureRenderer& renderer, MaterialAsset::ptr material)
		{
			HAL::Texture::ptr target(new HAL::Texture(RenderSystem::get().get_device(),
				HAL::ResourceDesc::tex2d(HAL::Format::R8G8B8A8_UNORM, { 256, 256 }, 1, 6,
					HAL::ResFlags::ShaderResource | HAL::ResFlags::RenderTarget | HAL::ResFlags::UnorderedAccess)));

			// The first draw creates the material's pipeline; its shaders compile in the background.
			renderer.draw(material, target);

			const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);

			while (!material->is_ready_to_draw() && std::chrono::steady_clock::now() < deadline)
				std::this_thread::sleep_for(std::chrono::milliseconds(50));

			renderer.draw(material, target);

			auto data = readback_texture(target->resource.get());
			auto& mip = data->array[0]->mips[0];
			std::vector<float> luminance(256 * 256);

			for (uint y = 0; y < 256; y++)
				for (uint x = 0; x < 256; x++)
				{
					auto px = reinterpret_cast<const uint8_t*>(mip->data.data() + (size_t)y * mip->width_stride) + x * 4;
					luminance[y * 256 + x] = (0.2126f * px[0] + 0.7152f * px[1] + 0.0722f * px[2]) / 255.0f;
				}

			return luminance;
		}

		// Fraction of pixels differing by more than `threshold`.
		inline float difference(const std::vector<float>& a, const std::vector<float>& b, float threshold = 0.05f)
		{
			size_t count = 0;

			for (size_t i = 0; i < a.size(); i++)
				count += std::abs(a[i] - b[i]) > threshold;

			return float(count) / float(a.size());
		}

		inline float mean(const std::vector<float>& v)
		{
			double sum = 0;

			for (float x : v)
				sum += x;

			return float(sum / v.size());
		}
	}

	// A mesh's asset-browser preview is drawn with its materials' pipelines built: drawn
	// straight away they are still compiling and every draw is skipped (a black preview).
	TEST(MaterialX.GPU, MeshPreviewWaitsForMaterials)
	{
		if (!AssetRenderer::is_good())
			throw Test::TestSkipped("this backend has no asset renderer");

		auto mesh = EngineAssets::preview_rounded_cube.get_asset();

		HAL::Texture::ptr target(new HAL::Texture(RenderSystem::get().get_device(),
			HAL::ResourceDesc::tex2d(HAL::Format::R8G8B8A8_UNORM, { 256, 256 }, 1, 6,
				HAL::ResFlags::ShaderResource | HAL::ResFlags::RenderTarget | HAL::ResFlags::UnorderedAccess)));

		mx_import::update_preview_when_ready(*mesh, target);

		auto data = readback_texture(target->resource.get());
		auto& mip = data->array[0]->mips[0];
		size_t lit = 0;

		for (uint y = 0; y < 256; y++)
			for (uint x = 0; x < 256; x++)
			{
				auto px = reinterpret_cast<const uint8_t*>(mip->data.data() + (size_t)y * mip->width_stride) + x * 4;
				lit += (px[0] + px[1] + px[2]) > 30;
			}

		// The floor and the object cover most of the frame; an all-skipped draw leaves it black.
		if (lit < 256 * 256 / 10)
			throw Test::TestFailure("only " + std::to_string(100.0f * lit / (256 * 256)) + "% of the mesh preview is lit");
	}

	// The very first thumbnail the asset renderer draws, with nothing drawn before it, shows the
	// object: a red diffuse ball must be red somewhere. (Run alone: `--filter=FirstThumbnail`.)
	TEST(MaterialX.GPU, FirstThumbnailShowsTheObject)
	{
		using namespace preview_detail;

		if (!AssetRenderer::is_good())
			throw Test::TestSkipped("this backend has no asset renderer");

		auto material = make_material(R"(<input name="base_color" type="color3" value="0.9, 0.05, 0.05" /><input name="specular_roughness" type="float" value="0.8" />)");

		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);

		while (!material->is_ready_to_draw() && std::chrono::steady_clock::now() < deadline)
			std::this_thread::sleep_for(std::chrono::milliseconds(50));

		HAL::Texture::ptr target(new HAL::Texture(RenderSystem::get().get_device(),
			HAL::ResourceDesc::tex2d(HAL::Format::R8G8B8A8_UNORM, { 256, 256 }, 1, 6,
				HAL::ResFlags::ShaderResource | HAL::ResFlags::RenderTarget | HAL::ResFlags::UnorderedAccess)));

		// One draw, the first of the process.
		AssetRenderer::get().draw(material, target);

		auto data = readback_texture(target->resource.get());
		auto& mip = data->array[0]->mips[0];
		size_t red = 0, lit = 0;

		for (uint y = 0; y < 256; y++)
			for (uint x = 0; x < 256; x++)
			{
				auto px = reinterpret_cast<const uint8_t*>(mip->data.data() + (size_t)y * mip->width_stride) + x * 4;
				lit += (px[0] + px[1] + px[2]) > 30;
				red += px[0] > 80 && px[0] > 2 * px[1] && px[0] > 2 * px[2];
			}

		if (lit < 256 * 256 / 5 || red < 256 * 256 / 100)
			throw Test::TestFailure("first thumbnail: " + std::to_string(100.0f * lit / (256 * 256)) + "% lit, " + std::to_string(100.0f * red / (256 * 256)) + "% red");
	}

	// Each preview shape loads and puts the material on screen: a bright red diffuse object
	// must turn a good part of the frame red, and a different shape must look different.
	TEST(MaterialX.GPU, PreviewShapes)
	{
		using namespace preview_detail;

		SceneTextureRenderer renderer;
		auto material = make_material(R"(<input name="base_color" type="color3" value="0.9, 0.05, 0.05" /><input name="specular_roughness" type="float" value="0.8" />)");

		std::vector<std::vector<float>> images;

		for (auto shape : { PreviewShape::Sphere, PreviewShape::RoundedCube, PreviewShape::Slab, PreviewShape::Cloth })
		{
			renderer.get_settings().shape = shape;
			images.push_back(render(renderer, material));

			// Something other than the background is drawn.
			if (mean(images.back()) < 0.01f)
				throw Test::TestFailure("shape " + std::to_string((int)shape) + " renders black");
		}

		for (size_t i = 1; i < images.size(); i++)
			if (difference(images[0], images[i]) < 0.02f)
				throw Test::TestFailure("shape " + std::to_string(i) + " looks like the sphere");
	}

	// The studio environment gives a metal something to reflect that the sky doesn't.
	TEST(MaterialX.GPU, PreviewStudioEnvironment)
	{
		using namespace preview_detail;

		SceneTextureRenderer renderer;
		renderer.get_settings().shape = PreviewShape::Sphere;
		auto chrome = make_material(R"(<input name="metalness" type="float" value="1.0" /><input name="specular_roughness" type="float" value="0.05" /><input name="base_color" type="color3" value="0.95, 0.95, 0.95" />)");

		auto sky = render(renderer, chrome);
		renderer.get_settings().environment = PreviewEnvironment::Studio;
		auto studio = render(renderer, chrome);

		const float changed = difference(sky, studio, 0.1f);

		if (changed < 0.1f)
			throw Test::TestFailure("only " + std::to_string(changed * 100) + "% of the preview changes in the studio");

		// Fill light off leaves the key: the picture changes, but less than changing the environment.
		renderer.get_settings().studio_fill = 0.0f;
		auto no_fill = render(renderer, chrome);

		if (difference(studio, no_fill, 0.02f) < 0.005f)
			throw Test::TestFailure("the fill slider changes nothing");
	}

	// Sun direction moves the light; the lobe selector shows what the material's extra lobe does.
	TEST(MaterialX.GPU, PreviewLightAndLobes)
	{
		using namespace preview_detail;

		SceneTextureRenderer renderer;
		renderer.get_settings().shape = PreviewShape::Sphere;
		auto coated = make_material(R"(<input name="base_color" type="color3" value="0.6, 0.05, 0.05" /><input name="specular_roughness" type="float" value="0.6" /><input name="coat" type="float" value="1.0" /><input name="coat_roughness" type="float" value="0.02" />)");

		auto noon = render(renderer, coated);
		renderer.get_settings().sun_azimuth = 225.0f;
		auto behind = render(renderer, coated);

		if (difference(noon, behind) < 0.05f)
			throw Test::TestFailure("moving the sun changes under 5% of the preview");

		renderer.get_settings().sun_azimuth = 45.0f;
		renderer.get_settings().lobes = PreviewLobes::WithoutLobe;
		auto without = render(renderer, coated);

		// The coat adds a sharp reflection: with and without differ on part of the ball.
		if (difference(noon, without, 0.03f) < 0.005f)
			throw Test::TestFailure("the coat changes nothing in the preview");

		renderer.get_settings().lobes = PreviewLobes::LobeDifference;
		auto difference_view = render(renderer, coated);

		// The difference view is mostly black, with the coat's contribution lit.
		if (mean(difference_view) > 0.2f || mean(difference_view) < 0.0005f)
			throw Test::TestFailure("the lobe difference view averages " + std::to_string(mean(difference_view)));

		// A material without an extra lobe is the same with it hidden.
		renderer.get_settings().lobes = PreviewLobes::All;
		auto plain = make_material(R"(<input name="base_color" type="color3" value="0.6, 0.05, 0.05" /><input name="specular_roughness" type="float" value="0.6" />)");
		auto plain_all = render(renderer, plain);
		renderer.get_settings().lobes = PreviewLobes::WithoutLobe;
		auto plain_without = render(renderer, plain);

		if (difference(plain_all, plain_without, 0.01f) > 0.001f)
			throw Test::TestFailure("a plain material changes when its (absent) lobe is hidden");
	}

	// Thin film maps onto the graph's film outputs; it is the lowest-priority
	// shading model, so another one wins.
	TEST(MaterialX.GPU, ThinFilm)
	{
		using namespace mx_import;

		auto film = build(surface("standard_surface",
			R"(<input name="metalness" type="float" value="1.0" />
			   <input name="thin_film_thickness" type="float" value="20" />
			   <input name="thin_film_IOR" type="float" value="2.488" />)"));
		ASSERT_EQ(size_t(1), film.size());
		ASSERT_EQ(std::string(), close({ source_as<ScalarNode>(film[0].second->get_thin_film_thickness())->get_value() }, { 20.0f }));
		ASSERT_EQ(std::string(), close({ source_as<ScalarNode>(film[0].second->get_thin_film_ior())->get_value() }, { 2.488f }));

		auto none = build(surface("standard_surface", ""));
		ASSERT_EQ(size_t(1), none.size());
		ASSERT_TRUE(source(none[0].second->get_thin_film_thickness()) == nullptr);

		auto coated = build(surface("standard_surface",
			R"(<input name="coat" type="float" value="1.0" />
			   <input name="thin_film_thickness" type="float" value="20" />)"));
		ASSERT_EQ(size_t(1), coated.size());
		ASSERT_TRUE(source(coated[0].second->get_thin_film_thickness()) == nullptr);

		// OpenPBR's film weight gates it.
		auto off = build(surface("open_pbr_surface",
			R"(<input name="thin_film_weight" type="float" value="0.0" />
			   <input name="thin_film_thickness" type="float" value="400" />)"));
		ASSERT_EQ(size_t(1), off.size());
		ASSERT_TRUE(source(off[0].second->get_thin_film_thickness()) == nullptr);
	}

	// The transparency mode follows from the wiring: transmission (or IOR) wired
	// -> Translucent, else opacity wired -> Masked, else Opaque. Generating the
	// material also builds the translucent hit shader variant for the first.
	TEST(MaterialX.GPU, TransparencyModes)
	{
		using namespace mx_import;

		auto mode_of = [&](const std::string& inputs, const std::string& extra = "", const std::string& category = "standard_surface")
		{
			auto graphs = build(surface(category, inputs, extra));

			if (graphs.size() != 1)
				throw Test::TestFailure("import produced " + std::to_string(graphs.size()) + " graphs");

			Materials::UniversalMaterial material(graphs[0].second);
			material.generate_material();
			return material.get_transparency_mode();
		};

		ASSERT_EQ((int)Meshes::TransparencyMode::Opaque, (int)mode_of(""));
		ASSERT_EQ((int)Meshes::TransparencyMode::Translucent, (int)mode_of(R"(<input name="transmission" type="float" value="0.7" />)"));

		// A constant opacity is a blended surface; one driven by a node is a cutout.
		ASSERT_EQ((int)Meshes::TransparencyMode::Translucent, (int)mode_of(R"(<input name="opacity" type="color3" value="0.5, 0.5, 0.5" />)"));
		ASSERT_EQ((int)Meshes::TransparencyMode::Masked, (int)mode_of(
			R"(<input name="opacity" type="float" nodename="mask" />)", R"(<noise2d name="mask" type="float" />)"));

		// glTF says which: mask cuts out, blend blends, the default ignores alpha.
		ASSERT_EQ((int)Meshes::TransparencyMode::Masked, (int)mode_of(R"(<input name="alpha" type="float" value="0.5" /><input name="alpha_mode" type="integer" value="1" />)", "", "gltf_pbr"));
		ASSERT_EQ((int)Meshes::TransparencyMode::Translucent, (int)mode_of(R"(<input name="alpha" type="float" value="0.5" /><input name="alpha_mode" type="integer" value="2" />)", "", "gltf_pbr"));
		ASSERT_EQ((int)Meshes::TransparencyMode::Opaque, (int)mode_of(R"(<input name="alpha" type="float" value="0.5" />)", "", "gltf_pbr"));
	}

	// A constant node feeding a matching-type input generates a shader that builds.
	TEST(MaterialX.GPU, ConstantNodeInput)
	{
		using namespace mx_import;

		auto graphs = build(surface("standard_surface",
			R"(<input name="specular_roughness" type="float" nodename="rough" />)",
			R"(<constant name="rough" type="float"><input name="value" type="float" value="0.35" /></constant>)"));
		ASSERT_EQ(size_t(1), graphs.size());

		Materials::UniversalMaterial material(graphs[0].second);
		material.generate_material();
		// Folded into the input's constant rather than built as a node.
		auto* rough = source_as<ScalarNode>(graphs[0].second->get_roughness());
		ASSERT_TRUE(rough != nullptr);
		ASSERT_EQ(std::string(), close({ rough->get_value() }, { 0.35f }));
	}

	// Opacity's cutoff: a blended surface wires the threshold to 0, a cutout keeps
	// the default 0.5 unless the file sets another.
	TEST(MaterialX.GPU, OpacityThreshold)
	{
		using namespace mx_import;

		auto threshold = [&](const std::string& category, const std::string& inputs) -> std::pair<bool, float>
		{
			auto graphs = build(surface(category, inputs));

			if (graphs.size() != 1)
				throw Test::TestFailure("import produced " + std::to_string(graphs.size()) + " graphs");

			auto* node = source_as<ScalarNode>(graphs[0].second->get_opacity_threshold());
			return { node != nullptr, node ? node->get_value() : 0.5f };
		};

		auto blend = threshold("standard_surface", R"(<input name="opacity" type="color3" value="0.4, 0.4, 0.4" />)");
		ASSERT_TRUE(blend.first);
		ASSERT_EQ(std::string(), close({ blend.second }, { 0.0f }));

		auto cutout = threshold("gltf_pbr", R"(<input name="alpha" type="float" value="0.5" /><input name="alpha_mode" type="integer" value="1" /><input name="alpha_cutoff" type="float" value="0.3" />)");
		ASSERT_TRUE(cutout.first);
		ASSERT_EQ(std::string(), close({ cutout.second }, { 0.3f }));

		// The default cutoff is the graph's own default, so nothing is wired.
		ASSERT_TRUE(!threshold("gltf_pbr", R"(<input name="alpha" type="float" value="0.5" /><input name="alpha_mode" type="integer" value="1" />)").first);

		auto usd_cutout = threshold("UsdPreviewSurface", R"(<input name="opacity" type="float" value="0.5" /><input name="opacityThreshold" type="float" value="0.2" />)");
		ASSERT_TRUE(usd_cutout.first);
		ASSERT_EQ(std::string(), close({ usd_cutout.second }, { 0.2f }));

		// USD: a zero threshold blends.
		auto usd_blend = threshold("UsdPreviewSurface", R"(<input name="opacity" type="float" value="0.5" />)");
		ASSERT_TRUE(usd_blend.first);
		ASSERT_EQ(std::string(), close({ usd_blend.second }, { 0.0f }));
	}

	// A shader input wired to a <nodegraph> output (nodegraph="g" output="out"), the
	// way most exported materials are written, builds the graph's nodes instead of
	// being dropped: the inputs end up driven, not at constant defaults.
	TEST(MaterialX.GPU, NodeGraphInputs)
	{
		using namespace mx_import;

		auto graphs = build(surface("standard_surface",
			R"(<input name="base_color" type="color3" nodegraph="paint" output="paint_out" />
			   <input name="specular_roughness" type="float" nodegraph="paint" output="rough_out" />)",
			R"(<nodegraph name="paint">
			     <noise2d name="tint" type="color3" />
			     <noise2d name="scaled" type="float" />
			     <output name="paint_out" type="color3" nodename="tint" />
			     <output name="rough_out" type="float" nodename="scaled" />
			   </nodegraph>)"));

		ASSERT_EQ(size_t(1), graphs.size());
		auto& g = graphs[0].second;

		ASSERT_TRUE(source(g->get_base_color()) != nullptr);
		ASSERT_TRUE(dynamic_cast<VectorNode*>(source(g->get_base_color())) == nullptr);
		ASSERT_TRUE(source(g->get_roughness()) != nullptr);
		ASSERT_TRUE(dynamic_cast<ScalarNode*>(source(g->get_roughness())) == nullptr);
	}

	// GBufferDownsampler's roughness verdict decides which tiles trace their own
	// full-res reflection ray instead of copying the (isotropic) half-res one. A tile
	// holding an anisotropic pixel has to trace regardless of roughness and
	// metalness; the existing "glossy and metallic" rule still applies.
	TEST(MaterialX.GPU, TileClassifyAnisotropic)
	{
		auto& device = RenderSystem::get().get_device();
		constexpr uint W = 64, H = 64, T = W / 8;
		const auto rw = HAL::ResFlags::ShaderResource | HAL::ResFlags::UnorderedAccess;

		auto make = [&](HAL::Format format, uint w, uint h, HAL::ResFlags flags)
		{
			return std::make_shared<HAL::TextureResource>(device,
				HAL::ResourceDesc::tex2d(format, { w, h }, 1, 1, flags), HAL::HeapType::DEFAULT);
		};

		auto albedo_tex   = make(HAL::Format::R8G8B8A8_UNORM, W, H, HAL::ResFlags::ShaderResource);
		auto normals_tex  = make(HAL::Format::R8G8B8A8_UNORM, W, H, HAL::ResFlags::ShaderResource);
		auto material_tex = make(HAL::Format::R8G8B8A8_UNORM, W, H, HAL::ResFlags::ShaderResource);
		auto depth_tex    = make(HAL::Format::R32_FLOAT, W, H, HAL::ResFlags::ShaderResource);
		auto half_depth   = make(HAL::Format::R32_FLOAT, W / 2, H / 2, rw);
		auto half_normals = make(HAL::Format::R8G8B8A8_UNORM, W / 2, H / 2, rw);
		auto tile_mask    = make(HAL::Format::R8_UINT, W, H, rw);
		auto tile_flags   = make(HAL::Format::R8_UINT, T, T, rw);
		auto rough_flags  = make(HAL::Format::R8_UINT, T, T, rw);

		// A flat, rough, dielectric scene: nothing qualifies by itself.
		std::vector<uint8_t> albedo(W * H * 4, 0), normals(W * H * 4, 0), material(W * H * 4, 0);
		std::vector<float> depth(W * H, 0.5f);

		for (uint i = 0; i < W * H; i++)
		{
			normals[i * 4 + 0] = normals[i * 4 + 1] = 128;
			normals[i * 4 + 2] = 255;
			normals[i * 4 + 3] = 230;   // roughness 0.9: above the 0.5 threshold
		}

		auto pixel = [&](uint x, uint y) { return (size_t)(y * W + x) * 4; };

		// Tile (2, 3): one anisotropic pixel, nothing else special.
		material[pixel(20, 25) + 3] = 3;
		// Tile (5, 5): glossy and metallic -- the pre-existing rule, as a control.
		for (uint y = 40; y < 48; y++)
			for (uint x = 40; x < 48; x++)
			{
				albedo[pixel(x, y) + 3]  = 255;
				normals[pixel(x, y) + 3] = 25;   // roughness 0.1
			}
		// Tile (6, 1): metallic but rough, and tile (1, 6): glossy but dielectric --
		// each satisfies only half of the rule, so neither qualifies.
		for (uint y = 8; y < 16; y++)
			for (uint x = 48; x < 56; x++)
				albedo[pixel(x, y) + 3] = 255;
		for (uint y = 48; y < 56; y++)
			for (uint x = 8; x < 16; x++)
				normals[pixel(x, y) + 3] = 25;

		{
			auto upload = device.get_upload_list();
			auto put = [&](HAL::TextureResource* tex, const void* src, uint w, uint h, uint bytes_per_pixel)
			{
				upload->get_copy().update_texture(tex, ivec3(0, 0, 0), ivec3(w, h, 1), 0,
					reinterpret_cast<const char*>(src), w * bytes_per_pixel);
			};
			put(albedo_tex.get(),   albedo.data(),   W, H, 4);
			put(normals_tex.get(),  normals.data(),  W, H, 4);
			put(material_tex.get(), material.data(), W, H, 4);
			put(depth_tex.get(),    depth.data(),    W, H, 4);
			upload->execute_and_wait();
		}

		const auto counted = HAL::ResFlags::ShaderResource | HAL::ResFlags::UnorderedAccess;
		const uint tiles = T * T;
		HAL::StructuredBufferView<uint2> hi(device, tiles, HAL::CounterType::Self, counted);
		HAL::StructuredBufferView<uint2> low(device, tiles, HAL::CounterType::Self, counted);
		HAL::StructuredBufferView<uint2> rough_hi(device, tiles, HAL::CounterType::Self, counted);
		HAL::StructuredBufferView<uint2> rough_low(device, tiles, HAL::CounterType::Self, counted);

		{
			auto& queue = device.get_queue(HAL::CommandListType::DIRECT);
			auto  list  = queue->get_free_list();
			list->begin(L"TileClassify");

			HAL::Texture2DView albedo_view(albedo_tex, *list);
			HAL::Texture2DView normals_view(normals_tex, *list);
			HAL::Texture2DView material_view(material_tex, *list);
			HAL::Texture2DView depth_view(depth_tex, *list);
			HAL::Texture2DView half_depth_view(half_depth, *list);
			HAL::Texture2DView half_normals_view(half_normals, *list);
			HAL::Texture2DView mask_view(tile_mask, *list);
			HAL::Texture2DView flags_view(tile_flags, *list);
			HAL::Texture2DView rough_flags_view(rough_flags, *list);

			auto& compute = list->get_compute();
			compute.set_signature(Layouts::DefaultLayout);

			Slots::Meshes::TileClassifyData params;
			params.GetGbuffer().GetAlbedo()   = albedo_view.texture_2d;
			params.GetGbuffer().GetNormals()  = normals_view.texture_2d;
			params.GetGbuffer().GetMaterial() = material_view.texture_2d;
			params.GetGbuffer().GetSpecular() = albedo_view.texture_2d;
			params.GetGbuffer().GetMotion()   = albedo_view.texture_2d;
			params.GetGbuffer().GetDepth()    = depth_view.texture_2d;
			params.GetHalf_depth()   = half_depth_view.rw_texture_2d;
			params.GetHalf_normals() = half_normals_view.rw_texture_2d;
			params.GetTile_hi()      = hi.append_structured_buffer;
			params.GetTile_low()     = low.append_structured_buffer;
			params.GetTile_mask()    = mask_view.rw_texture_2d;
			params.GetTile_flags()   = flags_view.rw_texture_2d;
			params.GetTile_roughness_hi()    = rough_hi.append_structured_buffer;
			params.GetTile_roughness_low()   = rough_low.append_structured_buffer;
			params.GetTile_roughness_flags() = rough_flags_view.rw_texture_2d;
			params.GetRoughness_threshold()  = 0.5f;
			params.GetMetallic_threshold()   = 0.05f;
			compute.set(params);

			compute.clear_counter(hi);
			compute.clear_counter(low);
			compute.clear_counter(rough_hi);
			compute.clear_counter(rough_low);
			compute.set_pipeline<PSOS::Meshes::GBufferDownsample>();
			compute.dispatch(ivec2{ int(W), int(H) }, ivec2{ 8, 8 });
			list->execute_and_wait();
		}

		auto data = readback_texture(rough_flags.get());
		auto& mip = data->array[0]->mips[0];
		auto flag = [&](uint x, uint y) { return int(mip->data[(size_t)y * mip->width_stride + x]); };

		std::string failures;

		for (uint y = 0; y < T; y++)
			for (uint x = 0; x < T; x++)
			{
				const int expected = (x == 2 && y == 3) || (x == 5 && y == 5) ? 1 : 0;

				if (flag(x, y) != expected)
					failures += "tile (" + std::to_string(x) + "," + std::to_string(y) + ") is " + std::to_string(flag(x, y))
						+ ", expected " + std::to_string(expected) + "\n";
			}

		ASSERT_EQ(std::string(), failures);
	}

	// subsurface_color is the diffuse colour of the scattering part: the base
	// colour blends towards it by the subsurface weight.
	TEST(MaterialX.GPU, SubsurfaceColor)
	{
		using namespace mx_import;

		auto graphs = build(surface("standard_surface",
			R"(<input name="base_color" type="color3" value="0.8, 0.5, 0.4" />
			   <input name="subsurface" type="float" value="0.5" />
			   <input name="subsurface_color" type="color3" value="0.2, 0.1, 0.0" />)"));
		ASSERT_EQ(size_t(1), graphs.size());
		ASSERT_EQ(std::string(), close(value_of(source_as<VectorNode>(graphs[0].second->get_base_color())), { 0.5f, 0.3f, 0.2f, 1.0f }));

		// Left alone when another shading model took the slot (subsurface is dropped).
		auto coated = build(surface("standard_surface",
			R"(<input name="base_color" type="color3" value="0.8, 0.5, 0.4" />
			   <input name="coat" type="float" value="1.0" />
			   <input name="subsurface" type="float" value="1.0" />
			   <input name="subsurface_color" type="color3" value="0.2, 0.1, 0.0" />)"));
		ASSERT_EQ(size_t(1), coated.size());
		ASSERT_EQ(std::string(), close(value_of(source_as<VectorNode>(coated[0].second->get_base_color())), { 0.8f, 0.5f, 0.4f, 1.0f }));
	}

	// triplanarprojection: three image files become three texture inputs, and its
	// upaxis is an editable int constant.
	TEST(MaterialX.GPU, TriplanarImport)
	{
		using namespace mx_import;

		std::string icon = std::filesystem::absolute(to_path(L"resources/icon.jpg")).generic_string();
		auto file = [&](const char* name) { return std::string("<input name=\"") + name + "\" type=\"filename\" value=\"" + icon + "\" />"; };

		auto graphs = build(surface("standard_surface",
			R"(<input name="base_color" type="color3" nodename="tri" />)",
			"<triplanarprojection name=\"tri\" type=\"color3\">" + file("filex") + file("filey") + file("filez") +
			"<input name=\"upaxis\" type=\"integer\" value=\"1\" /><input name=\"blend\" type=\"float\" value=\"0.5\" /></triplanarprojection>"));

		ASSERT_EQ(size_t(1), graphs.size());
		auto* tri = source_as<MaterialXNode>(graphs[0].second->get_base_color());
		ASSERT_TRUE(tri != nullptr);
		ASSERT_EQ(std::string("ND_triplanarprojection_color3"), tri->get_nodedef());

		for (const char* name : { "filex", "filey", "filez" })
			ASSERT_TRUE(source_as<TextureAssetNode>(tri->get_input_by_name(name)) != nullptr);

		ASSERT_EQ(std::string(), close(tri->get_constant("upaxis"), { 1.0f }));
		ASSERT_EQ(std::string(), close(tri->get_constant("blend"), { 0.5f }));
	}

	TEST(MaterialX.GPU, Anisotropy)
	{
		using namespace mx_import;

		auto brushed = build(surface("standard_surface",
			R"(<input name="specular_anisotropy" type="float" value="0.8" />
			   <input name="specular_rotation" type="float" value="0.25" />)"));
		ASSERT_EQ(size_t(1), brushed.size());
		auto& g = brushed[0].second;
		ASSERT_EQ(std::string(), close({ source_as<ScalarNode>(g->get_anisotropy())->get_value() }, { 0.8f }));
		ASSERT_EQ(std::string(), close({ source_as<ScalarNode>(g->get_anisotropy_rotation())->get_value() }, { 0.25f }));

		// Lowest priority: a coat or sheen takes the one shading-model slot.
		auto coated = build(surface("standard_surface",
			R"(<input name="coat" type="float" value="1.0" />
			   <input name="specular_anisotropy" type="float" value="0.8" />)"));
		ASSERT_EQ(size_t(1), coated.size());
		ASSERT_TRUE(source(coated[0].second->get_coat()) != nullptr);
		ASSERT_TRUE(source(coated[0].second->get_anisotropy()) == nullptr);

		auto open = build(surface("open_pbr_surface",
			R"(<input name="specular_roughness_anisotropy" type="float" value="0.6" />)"));
		ASSERT_EQ(size_t(1), open.size());
		ASSERT_EQ(std::string(), close({ source_as<ScalarNode>(open[0].second->get_anisotropy())->get_value() }, { 0.6f }));
	}

	// Each supported surface shader maps its own parameter names.
	TEST(MaterialX.GPU, OtherSurfaceShaders)
	{
		using namespace mx_import;

		check_constants(build(surface("gltf_pbr",
			R"(<input name="base_color" type="color3" value="0.2, 0.4, 0.6" />
			   <input name="metallic" type="float" value="0.3" />
			   <input name="roughness" type="float" value="0.8" />)")),
			{ 0.2f, 0.4f, 0.6f, 1.0f }, 0.3f, 0.8f);

		check_constants(build(surface("UsdPreviewSurface",
			R"(<input name="diffuseColor" type="color3" value="0.2, 0.4, 0.6" />
			   <input name="metallic" type="float" value="0.25" />
			   <input name="roughness" type="float" value="0.75" />)")),
			{ 0.2f, 0.4f, 0.6f, 1.0f }, 0.25f, 0.75f);

		check_constants(build(surface("open_pbr_surface",
			R"(<input name="base_weight" type="float" value="0.5" />
			   <input name="base_color" type="color3" value="0.2, 0.4, 0.6" />
			   <input name="base_metalness" type="float" value="0.1" />
			   <input name="specular_roughness" type="float" value="0.45" />)")),
			{ 0.1f, 0.2f, 0.3f, 1.0f }, 0.1f, 0.45f);
	}

	// Connected inputs become nodes: their constants carry over, their
	// connections are rebuilt, and unconnected UV inputs still read the
	// graph's texcoord.
	TEST(MaterialX.GPU, ConnectedNodes)
	{
		using namespace mx_import;

		auto graphs = build(surface("standard_surface",
			R"(<input name="base_color" type="color3" nodename="checker" />
			   <input name="specular_roughness" type="float" nodename="rough" />)",
			R"(<checkerboard name="checker" type="color3">
			     <input name="color1" type="color3" value="0.9, 0.2, 0.1" />
			     <input name="uvtiling" type="vector2" value="8, 8" />
			   </checkerboard>
			   <noise2d name="rough" type="float">
			     <input name="amplitude" type="float" value="0.25" />
			     <input name="pivot" type="float" value="0.45" />
			   </noise2d>)"));

		ASSERT_EQ(size_t(1), graphs.size());
		auto& g = graphs[0].second;

		auto* checker = source_as<MaterialXNode>(g->get_base_color());
		auto* noise = source_as<MaterialXNode>(g->get_roughness());
		ASSERT_TRUE(checker && noise);

		ASSERT_EQ(std::string("ND_checkerboard_color3"), checker->get_nodedef());
		ASSERT_EQ(std::string("ND_noise2d_float"), noise->get_nodedef());

		ASSERT_EQ(std::string(), close(checker->get_constant("color1"), { 0.9f, 0.2f, 0.1f }));
		ASSERT_EQ(std::string(), close(checker->get_constant("uvtiling"), { 8.0f, 8.0f }));
		ASSERT_EQ(std::string(), close(noise->get_constant("amplitude"), { 0.25f }));
		ASSERT_EQ(std::string(), close(noise->get_constant("pivot"), { 0.45f }));

		// color2 was not in the file: still the nodedef default.
		ASSERT_EQ(std::string(), close(checker->get_constant("color2"), { 0.0f, 0.0f, 0.0f }));

		auto* graph_node = dynamic_cast<::FlowGraph::Node*>(g.get());
		ASSERT_TRUE(source(noise->get_input_by_name("texcoord")) == graph_node);
		ASSERT_TRUE(source(checker->get_input_by_name("texcoord")) == graph_node);
	}

	// Integer and boolean inputs are float uniforms like the rest, so the
	// importer sets them as constants on the node and they stay editable.
	TEST(MaterialX.GPU, IntegerInput)
	{
		using namespace mx_import;

		auto graphs = build(surface("standard_surface",
			R"(<input name="specular_roughness" type="float" nodename="fractal" />)",
			R"(<fractal2d name="fractal" type="float">
			     <input name="octaves" type="integer" value="5" />
			   </fractal2d>)"));

		ASSERT_EQ(size_t(1), graphs.size());
		auto* fractal = source_as<MaterialXNode>(graphs[0].second->get_roughness());
		ASSERT_TRUE(fractal != nullptr);

		ASSERT_TRUE(source(fractal->get_input_by_name("octaves")) == nullptr);
		ASSERT_EQ(std::string(), close(fractal->get_constant("octaves"), { 5.0f }));

		// An input the file leaves out keeps the nodedef default (3 octaves).
		auto defaulted = build(surface("standard_surface",
			R"(<input name="specular_roughness" type="float" nodename="fractal" />)",
			R"(<fractal2d name="fractal" type="float" />)"));
		ASSERT_EQ(size_t(1), defaulted.size());
		auto* plain = source_as<MaterialXNode>(defaulted[0].second->get_roughness());
		ASSERT_TRUE(plain != nullptr);
		ASSERT_EQ(std::string(), close(plain->get_constant("octaves"), { 3.0f }));

		// A boolean: range's doclamp defaults to false.
		auto clamped = build(surface("standard_surface",
			R"(<input name="specular_roughness" type="float" nodename="r" />)",
			R"(<range name="r" type="float"><input name="doclamp" type="boolean" value="true" /></range>)"));
		ASSERT_EQ(size_t(1), clamped.size());
		auto* range = source_as<MaterialXNode>(clamped[0].second->get_roughness());
		ASSERT_TRUE(range != nullptr);
		ASSERT_EQ(std::string(), close(range->get_constant("doclamp"), { 1.0f }));
	}

	// Image files become texture assets feeding the image node's file port; a
	// normalmap node is bypassed so the texel reaches the graph's normal output
	// as stored.
	TEST(MaterialX.GPU, TexturesAndNormalMap)
	{
		using namespace mx_import;

		std::string icon = std::filesystem::absolute(to_path(L"resources/icon.jpg")).generic_string();

		auto graphs = build(surface("standard_surface",
			R"(<input name="base_color" type="color3" nodename="albedo" />
			   <input name="normal" type="vector3" nodename="nmap" />)",
			"<image name=\"albedo\" type=\"color3\"><input name=\"file\" type=\"filename\" value=\"" + icon + "\" /></image>\n"
			"<image name=\"nimg\" type=\"vector3\"><input name=\"file\" type=\"filename\" value=\"" + icon + "\" /></image>\n"
			"<normalmap name=\"nmap\" type=\"vector3\"><input name=\"in\" type=\"vector3\" nodename=\"nimg\" /></normalmap>"));

		ASSERT_EQ(size_t(1), graphs.size());
		auto& g = graphs[0].second;

		auto* albedo = source_as<MaterialXNode>(g->get_base_color());
		ASSERT_TRUE(albedo != nullptr);
		ASSERT_EQ(std::string("ND_image_color3"), albedo->get_nodedef());
		ASSERT_TRUE(source_as<TextureAssetNode>(albedo->get_input_by_name("file")) != nullptr);

		auto* normal = source_as<MaterialXNode>(g->get_normals());
		ASSERT_TRUE(normal != nullptr);
		ASSERT_EQ(std::string("ND_image_vector3"), normal->get_nodedef());
		ASSERT_TRUE(source_as<TextureAssetNode>(normal->get_input_by_name("file")) != nullptr);
	}

	TEST(MaterialX.GPU, MultipleMaterialsAndRejects)
	{
		using namespace mx_import;

		auto two = build(
			"<standard_surface name=\"a\" type=\"surfaceshader\"><input name=\"metalness\" type=\"float\" value=\"0.1\" /></standard_surface>\n"
			"<standard_surface name=\"b\" type=\"surfaceshader\"><input name=\"metalness\" type=\"float\" value=\"0.9\" /></standard_surface>\n"
			"<surfacematerial name=\"first\" type=\"material\"><input name=\"surfaceshader\" type=\"surfaceshader\" nodename=\"a\" /></surfacematerial>\n"
			"<surfacematerial name=\"second\" type=\"material\"><input name=\"surfaceshader\" type=\"surfaceshader\" nodename=\"b\" /></surfacematerial>");

		ASSERT_EQ(size_t(2), two.size());
		ASSERT_EQ(std::string("first"), two[0].first);
		ASSERT_EQ(std::string("second"), two[1].first);
		ASSERT_EQ(std::string(), close({ source_as<ScalarNode>(two[0].second->get_mettalic())->get_value() }, { 0.1f }));
		ASSERT_EQ(std::string(), close({ source_as<ScalarNode>(two[1].second->get_mettalic())->get_value() }, { 0.9f }));

		// A shader the importer has no mapping for, and a file with no surface at all.
		ASSERT_EQ(size_t(0), build(surface("disney_principled", "")).size());
		ASSERT_EQ(size_t(0), build("<constant name=\"c\" type=\"float\"><input name=\"value\" type=\"float\" value=\"1\" /></constant>").size());
	}

	// A node the library can't build leaves the input at the shader's default
	// instead of failing the import.
	TEST(MaterialX.GPU, UnsupportedNodeFallsBack)
	{
		using namespace mx_import;

		auto graphs = build(surface("standard_surface",
			R"(<input name="base_color" type="color3" nodename="hexed" />)",
			// hextiledimage: no implementation yet.
			R"(<hextiledimage name="hexed" type="color3" />)"));

		ASSERT_EQ(size_t(1), graphs.size());
		auto* base = source_as<VectorNode>(graphs[0].second->get_base_color());
		ASSERT_TRUE(base != nullptr);
		ASSERT_EQ(std::string(), close(value_of(base), { 0.8f, 0.8f, 0.8f, 1.0f }));
	}

	// geomcolor has no vertex colours to read, so it is white: a graph that
	// multiplies by it still builds, driven rather than left at defaults.
	TEST(MaterialX.GPU, GeomColorIsWhite)
	{
		using namespace mx_import;

		auto graphs = build(surface("standard_surface",
			R"(<input name="base_color" type="color3" nodename="vertex" />)",
			R"(<geomcolor name="vertex" type="color3" />)"));

		ASSERT_EQ(size_t(1), graphs.size());
		auto* src = source(graphs[0].second->get_base_color());
		ASSERT_TRUE(src != nullptr);
		ASSERT_TRUE(dynamic_cast<VectorNode*>(src) == nullptr);
	}
}
