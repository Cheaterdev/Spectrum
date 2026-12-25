#pragma once
// Included after the imports by the Test.RenderSystem.FrameGraph*.ixx files.
namespace
{
	using namespace FrameGraph;
	using namespace Pipelines::FrameGraphTests;
	using TestState = Table::FrameGraphTests::FGTestState;

	constexpr int W = 64, H = 64;

	struct Color
	{
		uint8_t r, g, b;
		vec4 linear() const { return vec4(r / 255.0f, g / 255.0f, b / 255.0f, 1.0f); }
	};

	constexpr Color kRed    { 255,   0,   0 };
	constexpr Color kGreen  {   0, 255,   0 };
	constexpr Color kBlue   {   0,   0, 255 };
	constexpr Color kYellow { 255, 255,   0 };
	constexpr Color kPalette[] = { kRed, kGreen, kBlue, kYellow, { 255, 0, 255 }, { 0, 255, 255 } };

	std::shared_ptr<HAL::TextureResource> make_sink(int w = W, int h = H, uint array = 1, uint mips = 1,
	                                                HAL::Format format = HAL::Format::R8G8B8A8_UNORM)
	{
		return std::make_shared<HAL::TextureResource>(RenderSystem::get().get_device(),
			HAL::ResourceDesc::tex2d(format, { (uint)w, (uint)h }, array, mips),
			HAL::HeapType::DEFAULT);
	}

	// One full frame of `pipeline` on a persistent graph, with `sink` passed in
	// as FGT_Sink and FGTestState::size = `size`. Anything else in FGTestState
	// is set by the caller through state() before run().
	struct GraphRunner
	{
		Graph graph;
		int   frame = 0;

		// Runs every frame first, before add_passes and the pipeline's pre-setups
		// -- for scene updates, which main.cpp also does before both.
		std::function<void(Graph&)> on_frame_start;

		// Runs every frame after add_passes, before setup -- for per-frame graph
		// state such as slot generators, which reset() clears.
		std::function<void(Graph&)> on_frame;

		// Passes enabled in the most recent frame, for failure messages.
		std::string last_passes;

		// `frames` frames, each waited on, failing at the first frame after
		// which the device is lost. A lost device on NVIDIA Vulkan shows within
		// the first ~5-8 frames that run scene passes, hence the default.
		template<class Pipeline>
		void run_frames(Pipeline& pipeline, const std::shared_ptr<HAL::TextureResource>& sink,
		                ivec2 size, int frames = 16)
		{
			// SPECTRUM_TEST_FRAMES=<n> overrides the count, for soak runs.
			if (const char* env = std::getenv("SPECTRUM_TEST_FRAMES"); env && std::atoi(env) > 0)
				frames = std::atoi(env);

			for (int i = 0; i < frames; ++i)
			{
				run(pipeline, sink, size);
				if (RenderSystem::get().get_device().is_lost())
					throw Test::TestFailure("device lost after frame " + std::to_string(i)
						+ " (passes: " + last_passes + ")");
			}
		}

		TestState& state() { return graph.get_context<TestState>(); }

		template<class Pipeline>
		HAL::FenceWaiter run(Pipeline& pipeline, const std::shared_ptr<HAL::TextureResource>& sink,
		                     ivec2 size = ivec2(W, H), bool wait = true)
		{
			graph.start_new_frame();
			graph.get_context<TimeInfo>().frame = frame;
			state().size = size;
			if (on_frame_start)
				on_frame_start(graph);
			pipeline.add_passes(graph);
			if constexpr (requires { pipeline.run_pre_setups(graph); })
				pipeline.run_pre_setups(graph);
			if (on_frame)
				on_frame(graph);
			// After add_passes: TaskBuilder::init sizes per-resource state from
			// the pass count, so nothing may be created or passed before the
			// passes exist (ASSERT(!passes.empty())).
			graph.builder.pass_texture(ResourceID::FGT_Sink, sink, {}, ResourceFlags::Required);
			graph.setup();

			last_passes.clear();
			for (auto* pass : graph.builder.enabled_passes)
				last_passes += std::string(last_passes.empty() ? "" : ", ")
					+ std::string(pass->name.ptr, pass->name.ptr + std::wcslen(pass->name.ptr));

			graph.compile(frame++);
			graph.render();
			auto fence = graph.commit_command_lists();
			if (wait)
				fence.wait();
			graph.reset();
			return fence;
		}
	};

	// ---- render functions ------------------------------------------------------
	// `field` picks the Context member, since every test pass names its own.

	auto uav_clear(auto field, Color color, std::atomic<int>* renders = nullptr)
	{
		return [=](auto& data, FrameContext& ctx) {
			ctx.get_list()->clear_uav(field(data)->rw_texture_2d, color.linear());
			if (renders) ++*renders;
		};
	}

	auto rtv_clear(auto field, Color color)
	{
		return [=](auto& data, FrameContext& ctx) {
			HAL::CompiledRT rt;
			rt.table_rtv = field(data)->render_target;
			ctx.get_list()->get_graphics().set_rtv(rt,
				HAL::RTOptions::Default | HAL::RTOptions::ClearColor, 0.0f, 0, color.linear());
		};
	}

	auto copy_to_sink(auto field, ivec3 dst_offset = ivec3(0, 0, 0), ivec3 size = ivec3(W, H, 1))
	{
		return [=](auto& data, FrameContext& ctx) {
			ctx.get_list()->get_copy().copy_texture(data.FGT_Sink.info->resource, dst_offset,
				field(data).info->resource, ivec3(0, 0, 0), size);
		};
	}

	// Copies the first `count` subresources one to one; the sink has the same
	// mip/array layout as the source.
	auto copy_subresources_to_sink(auto field, uint count)
	{
		return [=](auto& data, FrameContext& ctx) {
			for (uint sub = 0; sub < count; ++sub)
				ctx.get_list()->get_copy().copy_texture(data.FGT_Sink.info->resource, sub, field(data).info->resource, sub);
		};
	}

	auto counter(std::atomic<int>& n)
	{
		return [&n](auto&, FrameContext&) { ++n; };
	}

	constexpr auto fA       = [](auto& d) -> auto& { return d.FGT_A; };
	constexpr auto fB       = [](auto& d) -> auto& { return d.FGT_B; };
	constexpr auto fANew    = [](auto& d) -> auto& { return d.FGT_ANew; };
	constexpr auto fStatic  = [](auto& d) -> auto& { return d.FGT_Static; };
	constexpr auto fHist    = [](auto& d) -> auto& { return d.FGT_Hist; };
	constexpr auto fHistPrv = [](auto& d) -> auto& { return d.FGT_HistPrev; };
	constexpr auto fUnused  = [](auto& d) -> auto& { return d.FGT_UnusedOut; };
	constexpr auto fReqOut  = [](auto& d) -> auto& { return d.FGT_RequiredOut; };
	constexpr auto fAlias0  = [](auto& d) -> auto& { return d.FGT_Alias0; };
	constexpr auto fAlias1  = [](auto& d) -> auto& { return d.FGT_Alias1; };
	constexpr auto fAlias2  = [](auto& d) -> auto& { return d.FGT_Alias2; };
	constexpr auto fMips    = [](auto& d) -> auto& { return d.FGT_Mips; };
	constexpr auto fArray   = [](auto& d) -> auto& { return d.FGT_Array; };
	constexpr auto fCube    = [](auto& d) -> auto& { return d.FGT_Cube; };
	constexpr auto fMipChain     = [](auto& d) -> auto& { return d.FGT_MipChain; };
	constexpr auto fCubeMipChain = [](auto& d) -> auto& { return d.FGT_CubeMipChain; };

	// ---- verification --------------------------------------------------------

	// Read a sink back once and check every region from that copy:
	// pass_texture() marks it frame_graph_managed for good, which opts it out of
	// the return-to-rest after an ordinary list uses it, so a second readback
	// list would start from the wrong assumed layout (#1334).
	HAL::TextureData::ptr read_sink(HAL::TextureResource* tex)
	{
		auto data = Test::readback_texture(tex);
		if (!data)
			throw Test::TestFailure("sink readback failed");
		return data;
	}

	// Every subresource of a sink, read back in ONE list (see read_sink).
	std::vector<HAL::TextureData::ptr> read_sink_subresources(HAL::TextureResource* tex)
	{
		auto& device = RenderSystem::get().get_device();
		auto& desc   = tex->get_desc().as_texture();
		const uint count = desc.array_size * desc.mip_levels;

		std::vector<HAL::TextureData::ptr> result(count);
		std::vector<std::future<bool>> pending;

		auto list = device.get_upload_list();
		for (uint sub = 0; sub < count; ++sub)
		{
			const uint mip = sub % desc.mip_levels;
			const uint w   = std::max(1u, (uint)desc.dimensions.x >> mip);
			const uint h   = std::max(1u, (uint)desc.dimensions.y >> mip);
			pending.push_back(list->get_copy().read_texture(tex, sub,
				[&result, sub, w, h, fmt = desc.format](std::span<std::byte> data, HAL::TextureFootprint layout) {
					result[sub] = HAL::TextureData::from_readback(w, h, fmt, data, layout);
				}));
		}
		list->execute_and_wait();
		for (auto& p : pending)
			p.wait();

		for (uint sub = 0; sub < count; ++sub)
			if (!result[sub])
				throw Test::TestFailure("readback failed for subresource " + std::to_string(sub));
		return result;
	}

	void expect_color(const HAL::TextureData& data, Color expected, const std::string& what,
	                  ivec2 origin = ivec2(0, 0), ivec2 size = ivec2(W, H))
	{
		auto& mip = data.array[0]->mips[0];
		for (int y = origin.y; y < origin.y + size.y; ++y)
			for (int x = origin.x; x < origin.x + size.x; ++x)
			{
				auto p = mip->data.data() + (size_t)y * mip->width_stride + (size_t)x * 4;
				if (std::abs(p[0] - expected.r) > 1 || std::abs(p[1] - expected.g) > 1 || std::abs(p[2] - expected.b) > 1)
				{
					throw Test::TestFailure(what + ": pixel (" + std::to_string(x) + "," + std::to_string(y)
						+ ") is (" + std::to_string(p[0]) + "," + std::to_string(p[1]) + "," + std::to_string(p[2])
						+ "), expected (" + std::to_string(expected.r) + "," + std::to_string(expected.g) + ","
						+ std::to_string(expected.b) + ")");
				}
			}
	}

	// ---- mip generation reference ---------------------------------------------

	using Image = std::vector<uint8_t>;   // tightly packed RGBA8

	Image mip_pattern(int size, int variant)
	{
		Image img((size_t)size * size * 4);
		for (int y = 0; y < size; ++y)
			for (int x = 0; x < size; ++x)
			{
				uint8_t* p = &img[((size_t)y * size + x) * 4];
				p[0] = uint8_t(x * 255 / (size - 1));
				p[1] = uint8_t(y * 255 / (size - 1));
				p[2] = uint8_t(((x ^ y) * 37 + variant * 41) & 255);
				p[3] = 255;
			}
		return img;
	}

	// The engine's generator box-filters 2x2 in linear space for non-sRGB
	// formats; this is the same filter on the CPU.
	Image box_downsample(const Image& src, int src_size)
	{
		const int dst_size = std::max(1, src_size / 2);
		Image dst((size_t)dst_size * dst_size * 4);
		for (int y = 0; y < dst_size; ++y)
			for (int x = 0; x < dst_size; ++x)
				for (int c = 0; c < 4; ++c)
				{
					auto at = [&](int sx, int sy) { return (int)src[((size_t)sy * src_size + sx) * 4 + c]; };
					const int sum = at(2 * x, 2 * y) + at(2 * x + 1, 2 * y) + at(2 * x, 2 * y + 1) + at(2 * x + 1, 2 * y + 1);
					dst[((size_t)y * dst_size + x) * 4 + c] = uint8_t((sum + 2) / 4);
				}
		return dst;
	}

	// Tolerance 2: the generator keeps intermediate mips of one dispatch in
	// full precision while the CPU chain rounds each level to 8 bits.
	void expect_image(const HAL::TextureData& data, const Image& expected, int size, const std::string& what)
	{
		auto& mip = data.array[0]->mips[0];
		for (int y = 0; y < size; ++y)
			for (int x = 0; x < size; ++x)
				for (int c = 0; c < 3; ++c)
				{
					const int actual = mip->data[(size_t)y * mip->width_stride + (size_t)x * 4 + c];
					const int want   = expected[((size_t)y * size + x) * 4 + c];
					if (std::abs(actual - want) > 2)
						throw Test::TestFailure(what + ": pixel (" + std::to_string(x) + "," + std::to_string(y) + ") channel "
							+ std::to_string(c) + " is " + std::to_string(actual) + ", box filter gives " + std::to_string(want));
				}
	}

	// ---- HDR input ---------------------------------------------------------------

	// Normal-range values only (the test ramps stay well inside half's range).
	uint16_t float_to_half(float f)
	{
		if (f == 0.0f)
			return 0;
		const uint32_t bits = std::bit_cast<uint32_t>(f);
		const uint32_t sign = (bits >> 16) & 0x8000;
		const int      exp  = int((bits >> 23) & 0xFF) - 127 + 15;
		const uint32_t mant = bits & 0x7FFFFF;
		// '+', not '|': a mantissa that rounds up to 0x400 must carry into the
		// exponent (OR halved values just below a power of two).
		return uint16_t(sign | ((uint32_t(std::clamp(exp, 1, 30)) << 10) + ((mant + 0x1000) >> 13)));
	}

	// Three horizontal bands (neutral, warm, cool), each a log-luminance ramp
	// from 2^-4 to 2^6 left to right: covers the toe, the mid tones and the
	// shoulder of a tonemap curve. RGBA16F, tightly packed.
	constexpr float kHdrMinLog = -4.0f, kHdrMaxLog = 6.0f;
	const vec3 kHdrTints[3] = { vec3(1.0f, 1.0f, 1.0f), vec3(1.0f, 0.6f, 0.3f), vec3(0.3f, 0.6f, 1.0f) };

	std::vector<uint16_t> hdr_ramp_image(int w, int h)
	{
		std::vector<uint16_t> px((size_t)w * h * 4);
		for (int y = 0; y < h; ++y)
		{
			const vec3 tint = kHdrTints[std::min(y * 3 / h, 2)];
			for (int x = 0; x < w; ++x)
			{
				const float lum = std::exp2(kHdrMinLog + (kHdrMaxLog - kHdrMinLog) * x / float(w - 1));
				uint16_t* p = &px[((size_t)y * w + x) * 4];
				p[0] = float_to_half(lum * tint.x);
				p[1] = float_to_half(lum * tint.y);
				p[2] = float_to_half(lum * tint.z);
				p[3] = float_to_half(1.0f);
			}
		}
		return px;
	}

	// Engine passes bind FrameInfo through the graph's slot setters; reset()
	// drops generators, so this goes in GraphRunner::on_frame.
	void add_frame_info(Graph& graph)
	{
		graph.add_slot_generator([](Graph& g) {
			Slots::Frame::FrameInfo fi;
			fi.GetSunDir().xyz     = g.get_context<SkyInfo>().sun_dir;
			fi.GetBrdf()           = EngineAssets::brdf.get_asset()->get_texture()->texture_3d().texture_3d;
			fi.GetBestFitNormals() = EngineAssets::best_fit_normals.get_asset()->get_texture()->texture_2d().texture_2d;
			g.register_slot_setter(fi.compile(*g.builder.current_frame));
		});
	}

	// ---- synthetic GBuffer ----------------------------------------------------------

	// Formats as scene.prism's Scene pass creates them. Top fifth is sky (depth
	// 0); below, normals sweep the hemisphere (azimuth with x, elevation with y)
	// over four albedo bands, the last one half metallic (albedo.a, which the
	// lighting scales by 1 - a).
	struct SyntheticGBuffer
	{
		int w, h;
		std::vector<uint8_t>  albedo, normals, specular, material;   // RGBA8; material zero = STANDARD
		std::vector<uint16_t> speed;                       // RG16F, zero
		std::vector<float>    depth;                       // R32

		SyntheticGBuffer(int w, int h) : w(w), h(h),
			albedo((size_t)w * h * 4), normals((size_t)w * h * 4), specular((size_t)w * h * 4, 0), material((size_t)w * h * 4, 0),
			speed((size_t)w * h * 2, 0), depth((size_t)w * h)
		{
			const uint8_t band_albedo[4][4] = { { 230, 60, 40, 0 }, { 60, 200, 80, 0 }, { 50, 90, 220, 0 }, { 200, 200, 200, 128 } };
			for (int y = 0; y < h; ++y)
				for (int x = 0; x < w; ++x)
				{
					const size_t i = (size_t)y * w + x;
					depth[i] = y < h / 5 ? 0.0f : 0.5f;

					const float azimuth   = math::pi * 2.0f * x / w;
					const float elevation = math::pi * 0.5f * y / h;
					const vec3  n(std::cos(azimuth) * std::cos(elevation), std::sin(elevation), std::sin(azimuth) * std::cos(elevation));
					normals[i * 4 + 0] = uint8_t(std::lround((n.x * 0.5f + 0.5f) * 255));
					normals[i * 4 + 1] = uint8_t(std::lround((n.y * 0.5f + 0.5f) * 255));
					normals[i * 4 + 2] = uint8_t(std::lround((n.z * 0.5f + 0.5f) * 255));
					normals[i * 4 + 3] = 255;

					std::memcpy(&albedo[i * 4], band_albedo[std::min(x * 4 / w, 3)], 4);
				}
		}

		template<class Data>
		void upload(Data& data, FrameContext& ctx) const
		{
			auto& copy = ctx.get_list()->get_copy();
			auto  put  = [&](auto& handler, const void* src, uint bytes_per_pixel) {
				copy.update_texture(handler.info->resource, ivec3(0, 0, 0), ivec3(w, h, 1), 0,
					reinterpret_cast<const char*>(src), w * bytes_per_pixel);
			};
			put(data.GBuffer_Albedo,    albedo.data(),   4);
			put(data.GBuffer_Normals,   normals.data(),  4);
			put(data.GBuffer_Specular,  specular.data(), 4);
			put(data.GBuffer_Material,  material.data(), 4);
			put(data.GBuffer_Speed,     speed.data(),    4);
			put(data.GBuffer_DepthMips, depth.data(),    4);
		}

		// A metallic pixel also gets the base layer's GGX sun highlight
		// (common/lobes.hlsl base_sun_specular), which depends on the camera and
		// is not mirrored here: unshadowed() is its diffuse part only, a lower
		// bound for those pixels.
		bool metallic(int x, int y) const { return albedo[((size_t)y * w + x) * 4 + 3] > 0; }

		// vsm.hlsl's unshadowed_result(): 0 on sky, else
		// saturate(dot(N, L)) * albedo.rgb * (1 - albedo.a).
		vec3 unshadowed(int x, int y, vec3 sun) const
		{
			const size_t i = (size_t)y * w + x;
			if (depth[i] == 0.0f)
				return vec3(0, 0, 0);
			vec3 n(normals[i * 4] / 255.0f * 2 - 1, normals[i * 4 + 1] / 255.0f * 2 - 1, normals[i * 4 + 2] / 255.0f * 2 - 1);
			n = n.normalize();
			const float nl = std::clamp(n.x * sun.x + n.y * sun.y + n.z * sun.z, 0.0f, 1.0f);
			const float k  = nl * (1.0f - albedo[i * 4 + 3] / 255.0f);
			return vec3(albedo[i * 4] / 255.0f * k, albedo[i * 4 + 1] / 255.0f * k, albedo[i * 4 + 2] / 255.0f * k);
		}
	};

	float half_to_float_normal(uint16_t v)
	{
		return std::bit_cast<float>(((v & 0x8000u) << 16) | (((v >> 10) & 0x1Fu) ? ((((v >> 10) & 0x1Fu) + 112u) << 23) : 0u) | ((v & 0x3FFu) << 13));
	}

	template<class Pipeline>
	void check_async_queue(Color color, const std::string& what)
	{
		auto sink = make_sink();
		Pipeline p;
		p.fGT_ProduceUAV.render_func  = uav_clear(fA, color);
		p.fGT_CopyAToSink.render_func = copy_to_sink(fA);
		GraphRunner r;
		r.run(p, sink);
		expect_color(*read_sink(sink.get()), color, what);
	}
}
