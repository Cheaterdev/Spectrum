export module Test.HAL;

#define TEST_MODULE_ID HAL

export import Test.Framework;
export import Test.HAL.TextureUtils;

import Core;
import HAL;
import Graphics;
import GUI;
import Generated.Dev.Common;
import Generated.FrameGraphTests;
SETUP_CATEGORY(Core.HAL, []()
{
	if (!GraphicsSystem::create())
		Test::TestRegistry::Instance().SkipCategory("Core.HAL", "no suitable GPU device found");
});

TEARDOWN_CATEGORY(Core.HAL, []()
{
	GraphicsSystem::reset();
});

export namespace Test
{
	// Device tests
	TEST(Core.HAL, DeviceCreation)
	{
		ASSERT_TRUE(&RenderSystem::get().get_device() != nullptr);
	}

	TEST(Core.HAL, DeviceProperties)
	{
		const auto& props = RenderSystem::get().get_device().get_properties();
		ASSERT_TRUE(!props.name.empty());
	}

	TEST(Core.HAL, DeviceVRAM)
	{
		size_t vram = RenderSystem::get().get_device().get_vram();
		ASSERT_TRUE(vram > 0);
	}

	// "shaders/test_mounted" is mounted in Test.FileSystem.ixx.
	TEST(Core.HAL, ShaderInAMountedFolder)
	{
		if (!::HAL::ShaderCompiler::can_compile)
			return;

		const auto folder = std::filesystem::temp_directory_path() / "test_mounted_folder";
		std::filesystem::create_directories(folder);
		std::filesystem::copy_file(FileSystem::get().disk_path("shaders/streaming/stream_compact.hlsl"), folder / "stream_compact.hlsl",
			std::filesystem::copy_options::overwrite_existing);

		auto compile = [](const std::string& name, ResourceFileDepender& depender)
		{
			::HAL::ShaderInclude include(name, depender);
			return ::HAL::ShaderCompiler::get().compile_shader_file(name, {}, "cs_6_8", "CS", ::HAL::ShaderOptions::None, &include);
		};

		ResourceFileDepender depender, moved_depender;
		auto shader = compile("shaders/streaming/stream_compact.hlsl", depender);
		auto moved = compile("shaders/test_mounted/stream_compact.hlsl", moved_depender);

		ASSERT_TRUE(shader.has_value());
		ASSERT_TRUE(moved.has_value());
		ASSERT_TRUE(shader->blob == moved->blob);
		ASSERT_TRUE(moved_depender.get_files().size() > 1);
		ASSERT_EQ(depender.get_files().size(), moved_depender.get_files().size());
		for (auto& file : moved_depender.get_files())
		{
			const auto name = file.file_name.generic_string();
			ASSERT_TRUE(name.starts_with("shaders/") && !name.contains(".."));
		}

		std::filesystem::remove_all(folder);
	}

	// Shader files that a test edits, under "shaders/test_mounted" (mounted in Test.FileSystem.ixx).
	struct EditedShaders
	{
		std::filesystem::path folder = std::filesystem::temp_directory_path() / "test_mounted_folder";
		std::filesystem::file_time_type time = std::filesystem::file_time_type::clock::now();

		void write(const std::string& file, const std::string& text)
		{
			FileSystem::get().save_data(folder / file, text);
			// Later than the last one by more than the time step of any file system.
			time += std::chrono::seconds(3);
			std::filesystem::last_write_time(folder / file, time);
		}

		~EditedShaders()
		{
			std::error_code ec;
			std::filesystem::remove_all(folder, ec);
		}
	};

	// A pipeline changes only as a whole: every shader compiles and they fit together, or it stays as it was.
	TEST(Core.HAL, PipelineReload)
	{
		if (!::HAL::ShaderCompiler::can_compile)
			return;

		auto& device = RenderSystem::get().get_device();
		auto& reload = device.get_pipeline_reload();

		EditedShaders files;
		auto vertex = [&](const std::string& x) { files.write("reload_vs.hlsl", "#include \"reload_common.hlsl\"\nfloat4 VS(uint id : SV_VertexID) : SV_Position { return float4(" + x + ", id, 0, SCALE); }\n"); };
		auto pixel = [&](const std::string& name, const std::string& color) { files.write(name, "#include \"reload_common.hlsl\"\nfloat4 PS() : SV_Target { return float4(" + color + ", 0, 0, SCALE); }\n"); };
		files.write("reload_common.hlsl", "#define SCALE 1\n");
		vertex("0");
		pixel("reload_a.hlsl", "0");
		pixel("reload_b.hlsl", "0.5");
		pixel("reload_c.hlsl", "0.25");

		auto create = [&](const std::string& pixel_file, ::HAL::CullMode cull)
		{
			::HAL::PipelineStateDesc desc;
			desc.vertex = ::HAL::VertexShader::get_resource({ "shaders/test_mounted/reload_vs.hlsl", "VS", ::HAL::ShaderOptions::None, {} });
			desc.pixel = ::HAL::PixelShader::get_resource({ "shaders/test_mounted/" + pixel_file, "PS", ::HAL::ShaderOptions::None, {} });
			desc.rasterizer.cull_mode = cull;
			return ::HAL::PipelineState::create(device, desc, "ReloadTest");
		};

		auto a = create("reload_a.hlsl", ::HAL::CullMode::None);
		auto b = create("reload_b.hlsl", ::HAL::CullMode::None);
		ASSERT_TRUE(a->is_built() && b->is_built());
		ASSERT_FALSE(reload.update());
		ASSERT_FALSE(reload.apply());

		// The vertex shader they share is fine, a's pixel shader is not: b changes, a keeps both old shaders.
		auto old_a = a->get_tracked(), old_b = b->get_tracked();
		vertex("1");
		pixel("reload_a.hlsl", "broken");
		ASSERT_TRUE(reload.update());
		ASSERT_TRUE(b->get_tracked() == old_b);   // nothing changes before apply()
		ASSERT_TRUE(reload.apply());
		ASSERT_TRUE(a->get_tracked() == old_a);
		ASSERT_TRUE(b->get_tracked() != old_b && b->is_built());

		// The broken file is not compiled again until it changes.
		ASSERT_FALSE(reload.update());

		// A new pipeline of the new vertex shader and the old pixel shader would be a mix.
		auto mixed = create("reload_a.hlsl", ::HAL::CullMode::Front);
		ASSERT_FALSE(mixed->is_built());
		reload.update();
		reload.apply();
		ASSERT_FALSE(mixed->is_built());

		// Back to the text it had: the same code as before, but a has to catch up with the vertex shader.
		pixel("reload_a.hlsl", "0");
		ASSERT_TRUE(reload.update());
		ASSERT_TRUE(reload.apply());
		ASSERT_TRUE(a->get_tracked() != old_a && a->is_built());
		ASSERT_TRUE(mixed->is_built());

		// Every shader compiles, but the pixel shader reads what the vertex shader does not write.
		old_b = b->get_tracked();
		files.write("reload_b.hlsl", "float4 PS(float4 uv : TEXCOORD3) : SV_Target { return uv; }\n");
		reload.update();
		reload.apply();
		ASSERT_TRUE(b->get_tracked() == old_b);
		pixel("reload_b.hlsl", "0.75");
		ASSERT_TRUE(reload.update());
		ASSERT_TRUE(reload.apply());
		ASSERT_TRUE(b->get_tracked() != old_b && b->is_built());

		// One made from the old shaders after their replacements were built: applied together or not at all.
		old_a = a->get_tracked();
		vertex("2");
		ASSERT_TRUE(reload.update());
		auto late = create("reload_b.hlsl", ::HAL::CullMode::Front);
		auto old_late = late->get_tracked();
		ASSERT_TRUE(late->is_built());
		ASSERT_FALSE(reload.apply());
		ASSERT_TRUE(a->get_tracked() == old_a);
		ASSERT_TRUE(reload.update());
		ASSERT_TRUE(reload.apply());
		ASSERT_TRUE(a->get_tracked() != old_a && late->get_tracked() != old_late);

		// A shader loaded for the first time sees the new include, the loaded vertex shader saw the old one.
		files.write("reload_common.hlsl", "#define SCALE 2\n");
		auto c = create("reload_c.hlsl", ::HAL::CullMode::None);
		ASSERT_FALSE(c->is_built());
		ASSERT_TRUE(reload.update());
		ASSERT_TRUE(reload.apply());
		ASSERT_TRUE(c->is_built());

		// Still the same pipelines to whoever asks for them.
		ASSERT_TRUE(create("reload_a.hlsl", ::HAL::CullMode::None) == a);
	}

	// A ray tracing pipeline is one unit with its collections.
	TEST(Core.HAL, PipelineReloadRaytracing)
	{
		auto& device = RenderSystem::get().get_device();
		if (!::HAL::ShaderCompiler::can_compile || !device.is_rtx_supported())
			return;
		auto& reload = device.get_pipeline_reload();

		EditedShaders files;
		auto raygen = [&](const std::string& value) { files.write("reload_raygen.hlsl", "RWBuffer<float> result : register(u0);\n[shader(\"raygeneration\")] void ReloadRaygen() { float x = " + value + "; }\n"); };
		auto miss = [&](const std::string& value) { files.write("reload_miss.hlsl", "struct [raypayload] Payload { float value : read(caller) : write(miss); };\n[shader(\"miss\")] void ReloadMiss(inout Payload p) { p.value = " + value + "; }\n"); };
		raygen("1");
		miss("1");

		auto global_root = ::HAL::RootSignature::create_global(device);
		auto collection = [&](const std::string& file, const std::wstring& function)
		{
			::HAL::StateObjectDesc desc;
			desc.type = ::HAL::StateObjectType::Collection;
			desc.global_root = global_root;
			desc.max_trace_recursion_depth = 1;
			desc.max_payload_size_in_bytes = 4;
			desc.max_attribute_size_in_bytes = 8;
			::HAL::LibraryObject library;
			library.library = ::HAL::LibraryShader::get_resource({ "shaders/test_mounted/" + file, "", ::HAL::ShaderOptions::None, {} });
			library.export_shader(function);
			desc.libraries.push_back(library);
			return ::HAL::StateObject::create(desc);
		};

		::HAL::StateObjectDesc desc;
		desc.global_root = global_root;
		desc.collections = { collection("reload_raygen.hlsl", L"ReloadRaygen"), collection("reload_miss.hlsl", L"ReloadMiss") };
		auto pipeline = ::HAL::StateObject::create(desc);
		ASSERT_TRUE(pipeline->is_built());

		int changes = 0;
		pipeline->event_change = [&] { changes++; };

		auto old = pipeline->get_tracked();
		miss("2");
		raygen("broken");
		reload.update();
		reload.apply();
		ASSERT_TRUE(pipeline->get_tracked() == old);
		ASSERT_EQ(0, changes);

		raygen("1");
		ASSERT_TRUE(reload.update());
		ASSERT_TRUE(reload.apply());
		ASSERT_TRUE(pipeline->get_tracked() != old && pipeline->is_built());
		ASSERT_EQ(1, changes);
		ASSERT_TRUE(pipeline->get_shader_id(L"ReloadMiss") != ::HAL::ShaderIdentifier{});
	}

	// The debug buffer viewer finds the element type at run time (HAL::describe_elements).
	TEST(Core.HAL, DescribeBufferElements)
	{
		uint numbers[] = { 7, 8, 9 };
		auto tree = HAL::StructuredBufferView<uint>().describe(numbers, sizeof(numbers));
		ASSERT_EQ(size_t(3), tree->get_childs().size());
		ASSERT_TRUE(tree->get_childs().begin()->get()->get_name().find(L"7") != std::wstring::npos);

		using Element = Underlying<Table::Dev::DebugLineSegment>;
		std::vector<Element> lines(2);
		tree = HAL::StructuredBufferView<Table::Dev::DebugLineSegment>().describe(lines.data(), lines.size() * sizeof(Element));
		ASSERT_EQ(size_t(2), tree->get_childs().size());
		ASSERT_FALSE(tree->get_childs().begin()->get()->get_childs().empty());

		struct Unknown { uint value; } unknown[2] = {};
		tree = HAL::StructuredBufferView<Unknown>().describe(unknown, sizeof(unknown));
		ASSERT_TRUE(tree != nullptr);
		ASSERT_TRUE(tree->get_childs().empty());
		ASSERT_TRUE(tree->get_name().find(L"No view") != std::wstring::npos);
	}

	// Queue tests
	TEST(Core.HAL, GetDirectQueue)
	{
		auto& queue = RenderSystem::get().get_device().get_queue(HAL::CommandListType::DIRECT);
		ASSERT_TRUE(queue != nullptr);
	}

	TEST(Core.HAL, GetComputeQueue)
	{
		auto& queue = RenderSystem::get().get_device().get_queue(HAL::CommandListType::COMPUTE);
		ASSERT_TRUE(queue != nullptr);
	}

	TEST(Core.HAL, GetCopyQueue)
	{
		auto& queue = RenderSystem::get().get_device().get_queue(HAL::CommandListType::COPY);
		ASSERT_TRUE(queue != nullptr);
	}

	TEST(Core.HAL, QueueSignalAndWait)
	{
		auto& queue = RenderSystem::get().get_device().get_queue(HAL::CommandListType::DIRECT);
		queue->signal_and_wait();
		ASSERT_TRUE(true);
	}

	TEST(Core.HAL, QueueSignal)
	{
		auto& queue = RenderSystem::get().get_device().get_queue(HAL::CommandListType::DIRECT);
		auto waiter = queue->signal();
		waiter.wait();
		ASSERT_TRUE(true);
	}

	TEST(Core.HAL, ComputeQueueSignalAndWait)
	{
		auto& queue = RenderSystem::get().get_device().get_queue(HAL::CommandListType::COMPUTE);
		queue->signal_and_wait();
		ASSERT_TRUE(true);
	}

	TEST(Core.HAL, CopyQueueSignalAndWait)
	{
		auto& queue = RenderSystem::get().get_device().get_queue(HAL::CommandListType::COPY);
		queue->signal_and_wait();
		ASSERT_TRUE(true);
	}

	// Buffer creation tests
	TEST(Core.HAL, CreateUploadBuffer)
	{
		auto& device = RenderSystem::get().get_device();
		auto buffer = std::make_shared<HAL::Buffer>(device,
			HAL::ResourceDesc::buffer(256, HAL::ResFlags::None),
			HAL::HeapType::UPLOAD);
		ASSERT_TRUE(buffer != nullptr);
	}

	TEST(Core.HAL, CreateDefaultBuffer)
	{
		auto& device = RenderSystem::get().get_device();
		auto buffer = std::make_shared<HAL::Buffer>(device,
			HAL::ResourceDesc::buffer(256),
			HAL::HeapType::DEFAULT);
		ASSERT_TRUE(buffer != nullptr);
	}

	TEST(Core.HAL, CreateReadbackBuffer)
	{
		auto& device = RenderSystem::get().get_device();
		auto buffer = std::make_shared<HAL::Buffer>(device,
			HAL::ResourceDesc::buffer(256, HAL::ResFlags::None),
			HAL::HeapType::READBACK);
		ASSERT_TRUE(buffer != nullptr);
	}

	TEST(Core.HAL, CreateLargeBuffer)
	{
		auto& device = RenderSystem::get().get_device();
		constexpr size_t SIZE = 1024 * 1024; // 1 MB
		auto buffer = std::make_shared<HAL::Buffer>(device,
			HAL::ResourceDesc::buffer(SIZE),
			HAL::HeapType::DEFAULT);
		ASSERT_TRUE(buffer != nullptr);
		ASSERT_TRUE(buffer->get_size() >= SIZE);
	}

	TEST(Core.HAL, UploadBufferCPUAccess)
	{
		auto& device = RenderSystem::get().get_device();
		constexpr size_t SIZE = 256;
		auto buffer = std::make_shared<HAL::Buffer>(device,
			HAL::ResourceDesc::buffer(SIZE, HAL::ResFlags::None),
			HAL::HeapType::UPLOAD);
		auto data = buffer->cpu_data();
		ASSERT_TRUE(data.data() != nullptr);
		ASSERT_TRUE(data.size() >= SIZE);
	}

	TEST(Core.HAL, ReadbackBufferCPUAccess)
	{
		auto& device = RenderSystem::get().get_device();
		constexpr size_t SIZE = 256;
		auto buffer = std::make_shared<HAL::Buffer>(device,
			HAL::ResourceDesc::buffer(SIZE, HAL::ResFlags::None),
			HAL::HeapType::READBACK);
		auto data = buffer->cpu_data();
		ASSERT_TRUE(data.data() != nullptr);
	}

	TEST(Core.HAL, BufferHeapType)
	{
		auto& device = RenderSystem::get().get_device();
		auto upload = std::make_shared<HAL::Buffer>(device,
			HAL::ResourceDesc::buffer(256, HAL::ResFlags::None),
			HAL::HeapType::UPLOAD);
		auto def = std::make_shared<HAL::Buffer>(device,
			HAL::ResourceDesc::buffer(256),
			HAL::HeapType::DEFAULT);
		auto readback = std::make_shared<HAL::Buffer>(device,
			HAL::ResourceDesc::buffer(256, HAL::ResFlags::None),
			HAL::HeapType::READBACK);

		ASSERT_TRUE(upload->get_heap_type() == HAL::HeapType::UPLOAD);
		ASSERT_TRUE(def->get_heap_type() == HAL::HeapType::DEFAULT);
		ASSERT_TRUE(readback->get_heap_type() == HAL::HeapType::READBACK);
	}

	TEST(Core.HAL, BufferResourceDesc)
	{
		auto& device = RenderSystem::get().get_device();
		constexpr size_t SIZE = 512;
		auto buffer = std::make_shared<HAL::Buffer>(device,
			HAL::ResourceDesc::buffer(SIZE),
			HAL::HeapType::DEFAULT);
		ASSERT_TRUE(buffer->get_desc().is_buffer());
		ASSERT_TRUE(buffer->get_desc().as_buffer().size_in_bytes == SIZE);
	}

	// Texture creation tests
	TEST(Core.HAL, CreateTexture2D)
	{
		auto& device = RenderSystem::get().get_device();
		auto tex = std::make_shared<HAL::TextureResource>(device,
			HAL::ResourceDesc::tex2d(HAL::Format::R8G8B8A8_UNORM, {64, 64}, 1, 1),
			HAL::HeapType::DEFAULT);
		ASSERT_TRUE(tex != nullptr);
	}

	TEST(Core.HAL, CreateTexture2DUAV)
	{
		auto& device = RenderSystem::get().get_device();
		auto tex = std::make_shared<HAL::TextureResource>(device,
			HAL::ResourceDesc::tex2d(HAL::Format::R8G8B8A8_UNORM, {64, 64}, 1, 1,
				HAL::ResFlags::UnorderedAccess | HAL::ResFlags::ShaderResource),
			HAL::HeapType::DEFAULT);
		ASSERT_TRUE(tex != nullptr);
	}

	TEST(Core.HAL, TextureResourceDesc)
	{
		auto& device = RenderSystem::get().get_device();
		auto tex = std::make_shared<HAL::TextureResource>(device,
			HAL::ResourceDesc::tex2d(HAL::Format::R16G16B16A16_FLOAT, {128, 128}, 1, 1),
			HAL::HeapType::DEFAULT);
		ASSERT_TRUE(tex->get_desc().is_texture());
		const auto& tdesc = tex->get_desc().as_texture();
		ASSERT_TRUE(tdesc.dimensions.x == 128);
		ASSERT_TRUE(tdesc.dimensions.y == 128);
		ASSERT_TRUE(tdesc.format == HAL::Format::R16G16B16A16_FLOAT);
	}

	// Command list tests
	TEST(Core.HAL, ExecuteEmptyDirectCommandList)
	{
		auto& device = RenderSystem::get().get_device();
		auto& queue = device.get_queue(HAL::CommandListType::DIRECT);
		auto list = queue->get_free_list();
		list->begin(L"EmptyDirect");
		list->execute_and_wait();
		ASSERT_TRUE(true);
	}

	TEST(Core.HAL, ExecuteEmptyCopyCommandList)
	{
		auto& device = RenderSystem::get().get_device();
		auto& queue = device.get_queue(HAL::CommandListType::COPY);
		auto list = queue->get_free_list();
		list->begin(L"EmptyCopy");
		list->execute_and_wait();
		ASSERT_TRUE(true);
	}

	TEST(Core.HAL, ExecuteMultipleCommandLists)
	{
		auto& device = RenderSystem::get().get_device();
		auto& queue = device.get_queue(HAL::CommandListType::DIRECT);

		for (int i = 0; i < 3; ++i)
		{
			auto list = queue->get_free_list();
			list->begin(L"MultipleTest");
			list->execute_and_wait();
		}
		ASSERT_TRUE(true);
	}

	// Data upload/copy/readback round-trip
	TEST(Core.HAL, WriteToUploadBuffer)
	{
		auto& device = RenderSystem::get().get_device();
		constexpr size_t SIZE = 64;
		auto buffer = std::make_shared<HAL::Buffer>(device,
			HAL::ResourceDesc::buffer(SIZE, HAL::ResFlags::None),
			HAL::HeapType::UPLOAD);

		auto data = buffer->cpu_data();
		for (size_t i = 0; i < SIZE && i < data.size(); ++i)
			data[i] = static_cast<std::byte>(i & 0xFF);

		bool match = true;
		for (size_t i = 0; i < SIZE && i < data.size(); ++i)
		{
			if (data[i] != static_cast<std::byte>(i & 0xFF))
			{
				match = false;
				break;
			}
		}
		ASSERT_TRUE(match);
	}

	TEST(Core.HAL, BufferCopyUploadToReadback)
	{
		auto& device = RenderSystem::get().get_device();
		constexpr size_t SIZE = 256;

		auto upload = std::make_shared<HAL::Buffer>(device,
			HAL::ResourceDesc::buffer(SIZE, HAL::ResFlags::None),
			HAL::HeapType::UPLOAD);
		auto readback = std::make_shared<HAL::Buffer>(device,
			HAL::ResourceDesc::buffer(SIZE, HAL::ResFlags::None),
			HAL::HeapType::READBACK);

		auto src = upload->cpu_data();
		for (size_t i = 0; i < SIZE && i < src.size(); ++i)
			src[i] = static_cast<std::byte>((i * 3 + 7) & 0xFF);

		auto list = device.get_upload_list();
		list->get_copy().copy_buffer(readback.get(), 0, upload.get(), 0, SIZE);
		list->execute_and_wait();

		auto dst = readback->cpu_data();
		bool match = true;
		for (size_t i = 0; i < SIZE && i < dst.size(); ++i)
		{
			if (dst[i] != static_cast<std::byte>((i * 3 + 7) & 0xFF))
			{
				match = false;
				break;
			}
		}
		ASSERT_TRUE(match);
	}

	TEST(Core.HAL, UploadListHelperPattern)
	{
		auto& device = RenderSystem::get().get_device();
		constexpr size_t SIZE = 128;

		auto upload = std::make_shared<HAL::Buffer>(device,
			HAL::ResourceDesc::buffer(SIZE, HAL::ResFlags::None),
			HAL::HeapType::UPLOAD);
		auto readback = std::make_shared<HAL::Buffer>(device,
			HAL::ResourceDesc::buffer(SIZE, HAL::ResFlags::None),
			HAL::HeapType::READBACK);

		auto src = upload->cpu_data();
		std::fill(src.begin(), src.begin() + SIZE, static_cast<std::byte>(0xAB));

		auto list = device.get_upload_list();
		list->get_copy().copy_buffer(readback.get(), 0, upload.get(), 0, SIZE);
		list->execute_and_wait();

		auto dst = readback->cpu_data();
		ASSERT_TRUE(dst[0] == static_cast<std::byte>(0xAB));
		ASSERT_TRUE(dst[SIZE - 1] == static_cast<std::byte>(0xAB));
	}

	// Texture content tests
	TEST(Core.HAL, RainbowTexture)
	{
		auto& device = RenderSystem::get().get_device();
		constexpr uint WIDTH  = 256;
		constexpr uint HEIGHT = 64;

		auto tex = std::make_shared<HAL::TextureResource>(device,
			HAL::ResourceDesc::tex2d(HAL::Format::R8G8B8A8_UNORM, {WIDTH, HEIGHT}, 1, 1),
			HAL::HeapType::DEFAULT);

		// Generate rainbow pixels (hue varies with X)
		constexpr uint ROW_STRIDE = WIDTH * 4;
		std::vector<uint8_t> pixels(WIDTH * HEIGHT * 4);

		for (uint y = 0; y < HEIGHT; ++y)
		{
			for (uint x = 0; x < WIDTH; ++x)
			{
				float h = (float)x / WIDTH * 360.0f;
				float c = 1.0f;
				float xv = c * (1.0f - std::abs(std::fmod(h / 60.0f, 2.0f) - 1.0f));
				float r = 0, g = 0, b = 0;
				int hi = (int)(h / 60.0f) % 6;
				switch (hi)
				{
				case 0: r = c;  g = xv; b = 0;  break;
				case 1: r = xv; g = c;  b = 0;  break;
				case 2: r = 0;  g = c;  b = xv; break;
				case 3: r = 0;  g = xv; b = c;  break;
				case 4: r = xv; g = 0;  b = c;  break;
				default: r = c; g = 0;  b = xv; break;
				}

				size_t idx = ((size_t)y * WIDTH + x) * 4;
				pixels[idx + 0] = (uint8_t)(r * 255.0f + 0.5f);
				pixels[idx + 1] = (uint8_t)(g * 255.0f + 0.5f);
				pixels[idx + 2] = (uint8_t)(b * 255.0f + 0.5f);
				pixels[idx + 3] = 255;
			}
		}

		auto list = device.get_upload_list();
		list->get_copy().update_texture(tex.get(), ivec3(0, 0, 0), ivec3(WIDTH, HEIGHT, 1), 0,
			reinterpret_cast<const char*>(pixels.data()), ROW_STRIDE);
		list->execute_and_wait();

		ASSERT_TEXTURE(tex.get(), "rainbow");
	}

	TEST(Core.HAL, VerticalRainbowTexture)
	{
		auto& device = RenderSystem::get().get_device();
		constexpr uint WIDTH  = 64;
		constexpr uint HEIGHT = 256;

		auto tex = std::make_shared<HAL::TextureResource>(device,
			HAL::ResourceDesc::tex2d(HAL::Format::R8G8B8A8_UNORM, {WIDTH, HEIGHT}, 1, 1),
			HAL::HeapType::DEFAULT);

		// Generate rainbow pixels (hue varies with Y)
		constexpr uint ROW_STRIDE = WIDTH * 4;
		std::vector<uint8_t> pixels(WIDTH * HEIGHT * 4);

		for (uint y = 0; y < HEIGHT; ++y)
		{
			float h = (float)y / HEIGHT * 360.0f;
			float c = 1.0f;
			float xv = c * (1.0f - std::abs(std::fmod(h / 60.0f, 2.0f) - 1.0f));
			float r = 0, g = 0, b = 0;
			int hi = (int)(h / 60.0f) % 6;
			switch (hi)
			{
			case 0: r = c;  g = xv; b = 0;  break;
			case 1: r = xv; g = c;  b = 0;  break;
			case 2: r = 0;  g = c;  b = xv; break;
			case 3: r = 0;  g = xv; b = c;  break;
			case 4: r = xv; g = 0;  b = c;  break;
			default: r = c; g = 0;  b = xv; break;
			}

			uint8_t pr = (uint8_t)(r * 255.0f + 0.5f);
			uint8_t pg = (uint8_t)(g * 255.0f + 0.5f);
			uint8_t pb = (uint8_t)(b * 255.0f + 0.5f);

			for (uint x = 0; x < WIDTH; ++x)
			{
				size_t idx = ((size_t)y * WIDTH + x) * 4;
				pixels[idx + 0] = pr;
				pixels[idx + 1] = pg;
				pixels[idx + 2] = pb;
				pixels[idx + 3] = 255;
			}
		}

		auto list = device.get_upload_list();
		list->get_copy().update_texture(tex.get(), ivec3(0, 0, 0), ivec3(WIDTH, HEIGHT, 1), 0,
			reinterpret_cast<const char*>(pixels.data()), ROW_STRIDE);
		list->execute_and_wait();

		ASSERT_TEXTURE(tex.get(), "rainbow_vertical");
	}

	TEST(Core.HAL, LoadIconTexture)
	{
#ifdef SPECTRUM_PLATFORM_ANDROID
		throw Test::TestSkipped("the device has no JPEG decoder (textures are pre-baked by spectrum_tool)");
#endif
		auto& device = RenderSystem::get().get_device();

		auto file = FileSystem::get().get_file("resources/icon.jpg");
		ASSERT_TRUE(file != nullptr);

		auto td = HAL::TextureData::load_texture(file, 0);
		ASSERT_TRUE(td != nullptr);
		ASSERT_TRUE(!td->array.empty() && !td->array[0]->mips.empty());

		auto& mip0 = td->array[0]->mips[0];
		ASSERT_TRUE(mip0->width > 0 && mip0->height > 0);

		auto tex = std::make_shared<HAL::TextureResource>(device,
			HAL::ResourceDesc::tex2d(td->format, {mip0->width, mip0->height}, 1, 1),
			HAL::HeapType::DEFAULT);

		auto list = device.get_upload_list();
		list->get_copy().update_texture(tex.get(), ivec3(0, 0, 0),
			ivec3(mip0->width, mip0->height, 1), 0,
			reinterpret_cast<const char*>(mip0->data.data()), mip0->width_stride);
		list->execute_and_wait();

		ASSERT_TEXTURE(tex.get(), "icon");
	}

	// Texture clear tests
	TEST(Core.HAL, ClearTextureToColor)
	{
		auto& device = RenderSystem::get().get_device();
		constexpr uint WIDTH  = 64;
		constexpr uint HEIGHT = 64;

		auto tex = std::make_shared<HAL::TextureResource>(device,
			HAL::ResourceDesc::tex2d(HAL::Format::R8G8B8A8_UNORM, {WIDTH, HEIGHT}, 1, 1,
				HAL::ResFlags::RenderTarget),
			HAL::HeapType::DEFAULT);

		auto& queue = device.get_queue(HAL::CommandListType::DIRECT);
		auto list = queue->get_free_list();
		list->begin(L"ClearTextureToColor");

		HAL::Texture2DView view(tex, *list);

		HAL::CompiledRT compiled;
		compiled.table_rtv = view.render_target;

		list->get_graphics().set_rtv(compiled,
			HAL::RTOptions::SetHandles | HAL::RTOptions::ClearColor,
			0.0f, 0, vec4(0.2f, 0.5f, 0.8f, 1.0f));

		list->execute_and_wait();

		ASSERT_TEXTURE(tex.get(), "clear_color");
	}

	TEST(Core.HAL, ClearIgnoresScissor)
	{
		auto& device = RenderSystem::get().get_device();
		constexpr uint WIDTH  = 64;
		constexpr uint HEIGHT = 64;

		auto tex = std::make_shared<HAL::TextureResource>(device,
			HAL::ResourceDesc::tex2d(HAL::Format::R8G8B8A8_UNORM, {WIDTH, HEIGHT}, 1, 1,
				HAL::ResFlags::RenderTarget),
			HAL::HeapType::DEFAULT);

		auto& queue = device.get_queue(HAL::CommandListType::DIRECT);
		auto list = queue->get_free_list();
		list->begin(L"ClearIgnoresScissor");

		HAL::Texture2DView view(tex, *list);
		HAL::CompiledRT compiled;
		compiled.table_rtv = view.render_target;

		// Fill entire texture with orange as baseline
		list->get_graphics().set_rtv(compiled,
			HAL::RTOptions::SetHandles | HAL::RTOptions::ClearColor,
			0.0f, 0, vec4(1.0f, 0.5f, 0.0f, 1.0f));

		// Restrict scissor to top-left quadrant
		list->get_graphics().set_scissor({0, 0, (long)(WIDTH / 2), (long)(HEIGHT / 2)});

		// Clear to blue — should cover the entire texture regardless of scissor
		list->get_graphics().set_rtv(compiled,
			HAL::RTOptions::ClearColor,
			0.0f, 0, vec4(0.0f, 0.4f, 0.9f, 1.0f));

		list->execute_and_wait();

		ASSERT_TEXTURE(tex.get(), "clear_scissor");
	}

	TEST(Core.HAL, ClearTextureUAV)
	{
		auto& device = RenderSystem::get().get_device();
		constexpr uint WIDTH  = 64;
		constexpr uint HEIGHT = 64;

		auto tex = std::make_shared<HAL::TextureResource>(device,
			HAL::ResourceDesc::tex2d(HAL::Format::R8G8B8A8_UNORM, {WIDTH, HEIGHT}, 1, 1,
				HAL::ResFlags::UnorderedAccess),
			HAL::HeapType::DEFAULT);

		auto& queue = device.get_queue(HAL::CommandListType::DIRECT);
		auto list = queue->get_free_list();
		list->begin(L"ClearTextureUAV");

		HAL::Texture2DView view(tex, *list);
		list->clear_uav(view.rw_texture_2d, vec4(0.1f, 0.8f, 0.3f, 1.0f));

		list->execute_and_wait();

		ASSERT_TEXTURE(tex.get(), "clear_uav");
	}

	// neon.png as material textures load it (Texture::load_native): generated mips.
	HAL::TextureData::ptr load_mipped_test_texture()
	{
		auto file = FileSystem::get().get_file(L"resources/neon.png");
		if (!file)
			throw Test::TestFailure("resources/neon.png missing");
		auto data = HAL::TextureData::load_texture(file, HAL::TextureData::LoadFlags::GenerateMips);
		if (!data || data->mip_maps <= 3)
			throw Test::TestFailure("neon.png did not load with a mip chain");
		return data;
	}

	// Reads every mip of `texture` back and compares it byte for byte with `expected`.
	void expect_mips_match(HAL::TextureResource* texture, const HAL::TextureData& expected, HAL::Format format)
	{
		auto& device = RenderSystem::get().get_device();
		const uint mips = expected.mip_maps;
		const auto& want_mips = expected.array[0]->mips;

		std::vector<HAL::TextureData::ptr> actual(mips);
		std::vector<std::future<bool>> pending;
		auto list = device.get_upload_list();
		for (uint m = 0; m < mips; ++m)
			pending.push_back(list->get_copy().read_texture(texture, m,
				[&actual, m, w = want_mips[m]->width, h = want_mips[m]->height, format](std::span<std::byte> bytes, HAL::TextureFootprint layout)
				{
					actual[m] = HAL::TextureData::from_readback(w, h, format, bytes, layout);
				}));
		list->execute_and_wait();
		for (auto& p : pending)
			p.wait();

		for (uint m = 0; m < mips; ++m)
		{
			if (!actual[m])
				throw Test::TestFailure("readback failed for mip " + std::to_string(m));
			auto& got  = *actual[m]->array[0]->mips[0];
			auto& want = *want_mips[m];
			const uint row_bytes = got.width_stride;
			for (uint y = 0; y < want.num_rows; ++y)
				if (std::memcmp(got.data.data() + y * row_bytes, want.data.data() + y * want.width_stride, row_bytes) != 0)
					throw Test::TestFailure("mip " + std::to_string(m) + " (" + std::to_string(want.width) + "x" + std::to_string(want.height)
						+ ") differs from the loaded data at row " + std::to_string(y));
		}
	}

	// The texture data layout in asset files and the texture cache. Both backends must produce these exact numbers,
	// or a file one of them writes loads garbled on the other. On D3D12 they come from GetCopyableFootprints1, so
	// this also checks HAL::copyable_footprints (Vulkan's layout) against the runtime.
	TEST(Core.HAL, Texture_FileLayoutPinned)
	{
		struct Sub { uint64 offset; uint row_pitch, row_size, rows, depth; };
		struct Case
		{
			const char* name;
			HAL::ResourceDesc desc;
			uint first, count;
			uint64 total;
			std::vector<Sub> subs;
		};
		const std::vector<Case> cases = {
			{ "RGBA8 100x60, non-power-of-two", HAL::ResourceDesc::tex2d(HAL::Format::R8G8B8A8_UNORM, { 100, 60 }, 1, 1), 0, 1, 30608,
				{ { 0, 512, 400, 60, 1 } } },
			{ "RGBA8 64x64, full chain to 1x1", HAL::ResourceDesc::tex2d(HAL::Format::R8G8B8A8_UNORM, { 64, 64 }, 1, 7), 0, 7, 32260,
				{ { 0, 256, 256, 64, 1 }, { 16384, 256, 128, 32, 1 }, { 24576, 256, 64, 16, 1 }, { 28672, 256, 32, 8, 1 },
				  { 30720, 256, 16, 4, 1 }, { 31744, 256, 8, 2, 1 }, { 32256, 256, 4, 1, 1 } } },
			{ "BC1 20x12, mips below one block", HAL::ResourceDesc::tex2d(HAL::Format::BC1_UNORM, { 20, 12 }, 1, 5), 0, 5, 2568,
				{ { 0, 256, 40, 3, 1 }, { 1024, 256, 24, 2, 1 }, { 1536, 256, 16, 1, 1 }, { 2048, 256, 8, 1, 1 }, { 2560, 256, 8, 1, 1 } } },
			{ "BC7 256x256", HAL::ResourceDesc::tex2d(HAL::Format::BC7_UNORM, { 256, 256 }, 1, 1), 0, 1, 65536,
				{ { 0, 1024, 1024, 64, 1 } } },
			{ "RGBA16F 3D 24x10x5, two mips", HAL::ResourceDesc::tex3d(HAL::Format::R16G16B16A16_FLOAT, { 24, 10, 5 }, 2), 0, 2, 15200,
				{ { 0, 256, 192, 10, 5 }, { 12800, 256, 96, 5, 2 } } },
			{ "R8 3x3, second array slice alone", HAL::ResourceDesc::tex2d(HAL::Format::R8_UNORM, { 3, 3 }, 2, 1), 1, 1, 515,
				{ { 0, 256, 3, 3, 1 } } },
		};

		auto& device = RenderSystem::get().get_device();
		auto check = [](const Case& c, const HAL::TextureRangeLayout& got, const char* source)
		{
			auto fail = [&](const std::string& what)
			{
				throw Test::TestFailure(std::string(c.name) + " (" + source + "): " + what);
			};
			if (got.total_size != c.total)
				fail("total " + std::to_string(got.total_size) + ", expected " + std::to_string(c.total));
			if (got.subresources.size() != c.subs.size())
				fail("subresource count " + std::to_string(got.subresources.size()));
			for (size_t i = 0; i < c.subs.size(); i++)
			{
				const auto& g = got.subresources[i];
				const auto& e = c.subs[i];
				if (g.offset != e.offset || g.row_pitch != e.row_pitch || g.row_size != e.row_size || g.rows != e.rows ||
					g.depth != e.depth || g.slice_pitch != uint64(e.row_pitch) * e.rows)
					fail("subresource " + std::to_string(i) + ": offset " + std::to_string(g.offset) + ", pitch " +
						std::to_string(g.row_pitch) + ", row " + std::to_string(g.row_size) + ", rows " + std::to_string(g.rows) +
						", depth " + std::to_string(g.depth) + ", slice " + std::to_string(g.slice_pitch));
			}
		};
		for (const auto& c : cases)
		{
			check(c, device.get_texture_range_layout(c.desc, c.first, c.count), "device");
			check(c, HAL::copyable_footprints(c.desc.as_texture(), c.first, c.count), "copyable_footprints");
		}
	}

	// Every mip of a loaded texture must reach the GPU as loaded.
	TEST(Core.HAL, Texture_LoadedMipsUploadIntact)
	{
		auto data = load_mipped_test_texture();
		// upload_data retypes data->format; keep what the CPU mips hold.
		const HAL::Format format = data->format;
		auto expected = data;
		auto texture = HAL::Texture::create(RenderSystem::get().get_device(), data);
		ASSERT_TRUE(texture != nullptr);
		expect_mips_match(texture->resource.get(), *expected, format);
	}

	// The same, through the texture cache: the second get_resource deserializes
	// the cache file written by the first, the path every later app start takes.
	TEST(Core.HAL, Texture_CachedMipsIntact)
	{
		auto data = load_mipped_test_texture();
		const HAL::Format format = data->format;

		const HAL::TextureHeader header(L"resources/neon.png", false, true);
		ASSERT_TRUE(HAL::Texture::get_resource(header) != nullptr);
		HAL::Texture::reset_manager();
		auto cached = HAL::Texture::get_resource(header);
		ASSERT_TRUE(cached != nullptr);
		ASSERT_TRUE(cached->get_desc().as_texture().mip_levels == data->mip_maps);
		expect_mips_match(cached->resource.get(), *data, format);
	}

	// Texture filtering alone, against a D3D12 golden: every static sampler,
	// UNORM and sRGB views, footprints from magnified to past the last mip and
	// anisotropy up to 16:1 (fgt_sampler_probe.hlsl). Gradients are explicit,
	// so a mismatch here is the sampler or texture, not rasterization or
	// derivatives.
	TEST(Core.HAL, Sampler_FilteringProbe)
	{
		auto& device = RenderSystem::get().get_device();
		auto data = load_mipped_test_texture();
		auto texture = HAL::Texture::create(device, data);
		ASSERT_TRUE(texture != nullptr);

		constexpr uint W = 9 * 128, H = 512;
		auto output = std::make_shared<HAL::TextureResource>(device,
			HAL::ResourceDesc::tex2d(HAL::Format::R8G8B8A8_UNORM, { W, H }, 1, 1, HAL::ResFlags::UnorderedAccess),
			HAL::HeapType::DEFAULT);

		auto list = device.get_queue(HAL::CommandListType::DIRECT)->get_free_list();
		list->begin(L"Sampler probe");
		HAL::Texture2DView output_view(output, *list);
		auto& compute = list->get_compute();
		{
			Slots::FrameGraphTests::FGTSamplerProbe probe;
			probe.GetSize()     = uint2(W, H);
			probe.GetTex()      = texture->texture_2d().texture_2d;
			probe.GetTex_srgb() = texture->texture_2d_srgb().texture_2d;
			probe.GetOutput()   = output_view.rw_texture_2d;
			compute.set(probe);
		}
		compute.set_pipeline<PSOS::FrameGraphTests::FGTSamplerProbe>();
		compute.dispatch(ivec2(W, H), ivec2(8, 8));
		list->execute_and_wait();

		// The footprint sweeps across every mip boundary, where nearest-mip
		// selection rounds by each vendor's fixed-point LOD: AMD against the
		// NVIDIA golden differs on ~140 pixels there (point picks the other
		// mip; trilinear by 3/255). NVIDIA D3D12 vs Vulkan is exact.
		// Adreno against the NVIDIA golden: up to 4/255 (its fixed-point LOD blend), nothing beyond.
		ASSERT_TEXTURE_EX(output.get(), "sampler_probe", .tolerance = 4, .max_mismatch_fraction = 0.0005);
	}

	// Vulkan keeps Append/Consume counters in their own binding, written apart
	// from the view: reusing a slot for a counter-less or null UAV must clear it,
	// or the slot keeps a counter descriptor that may name a freed buffer.
	TEST(Core.HAL, Descriptor_CounterSlotReuse)
	{
		if (HAL::get_backend_name() != "vulkan")
			throw TestSkipped("D3D12 UAV descriptors embed their counter");

		auto& device = RenderSystem::get().get_device();
		auto data    = std::make_shared<HAL::Buffer>(device, HAL::ResourceDesc::buffer(1024, HAL::ResFlags::UnorderedAccess), HAL::HeapType::DEFAULT);
		auto counter = std::make_shared<HAL::Buffer>(device, HAL::ResourceDesc::buffer(256, HAL::ResFlags::UnorderedAccess), HAL::HeapType::DEFAULT);
		auto heap    = std::make_shared<HAL::DescriptorHeap>(device, 4, HAL::DescriptorHeapType::CBV_SRV_UAV, HAL::DescriptorHeapFlags::ShaderVisible);

		auto uav = [&](std::shared_ptr<HAL::Resource> counter_res)
		{
			return HAL::Views::UnorderedAccess{ data, HAL::Format::UNKNOWN,
				HAL::Views::UnorderedAccess::Buffer{ 0, 256, 4, false, 0, std::move(counter_res) } };
		};
		auto bound = [](auto& h, uint slot)
		{
			if constexpr (requires { h.has_counter_descriptor(slot); })
				return h.has_counter_descriptor(slot);
			else
				return false;
		};

		(*heap)[0].place(uav(counter));
		ASSERT_TRUE(bound(*heap, 0));
		(*heap)[0].place(uav(nullptr));
		ASSERT_FALSE(bound(*heap, 0));

		(*heap)[1].place(uav(counter));
		ASSERT_TRUE(bound(*heap, 1));
		(*heap)[1].place(HAL::Views::UnorderedAccess{ nullptr, HAL::Format::UNKNOWN, HAL::Views::UnorderedAccess::Buffer{} });
		ASSERT_FALSE(bound(*heap, 1));
	}
}
