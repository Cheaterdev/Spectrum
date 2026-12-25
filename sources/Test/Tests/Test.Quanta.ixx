module;

export module Test.Quanta;

#define TEST_MODULE_ID Quanta

export import Test.Framework;

import Core;
import HAL;
import RenderSystem;
import Graphics;

// Defined in RenderSystem/Quanta/QuantaBuilder.cpp (a plain TU).
extern "C++" Quanta::Mesh BuildQuanta(const uint32_t* indices, uint32_t index_count, const Quanta::Vertex* vertices, uint32_t vertex_count);

// Importing a model creates its materials, which need the graphics system (and leak GPU objects if it is
// never torn down).
SETUP_CATEGORY(Quanta.Import, []()
{
	if (!GraphicsSystem::create())
		Test::TestRegistry::Instance().SkipCategory("Quanta.Import", "no suitable GPU device found");
});

TEARDOWN_CATEGORY(Quanta.Import, []()
{
	GraphicsSystem::reset();
});

namespace
{
	struct TestMesh
	{
		std::vector<Quanta::Vertex> vertices;
		std::vector<uint32_t>       indices;
	};

	Quanta::Vertex make_vertex(float x, float y, float z, float nx, float ny, float nz, float u, float v)
	{
		Quanta::Vertex out{};
		out.position = float3(x, y, z);
		out.normal = float3(nx, ny, nz);
		out.uv = float2(u, v);
		out.tangent = float4(1, 0, 0, 1);
		return out;
	}

	// A closed mesh, the usual case: every edge has two triangles.
	TestMesh make_sphere(uint32_t slices, uint32_t stacks)
	{
		TestMesh m;
		for (uint32_t y = 0; y <= stacks; y++)
			for (uint32_t x = 0; x <= slices; x++)
			{
				float u = float(x) / slices, v = float(y) / stacks;
				float phi = v * 3.14159265f, theta = u * 2.0f * 3.14159265f;
				float nx = std::sin(phi) * std::cos(theta), ny = std::cos(phi), nz = std::sin(phi) * std::sin(theta);
				m.vertices.push_back(make_vertex(nx, ny, nz, nx, ny, nz, u, v));
			}
		for (uint32_t y = 0; y < stacks; y++)
			for (uint32_t x = 0; x < slices; x++)
			{
				uint32_t a = y * (slices + 1) + x, b = a + 1, c = a + slices + 1, d = c + 1;
				m.indices.insert(m.indices.end(), { a, c, b, b, c, d });
			}
		return m;
	}

	// An open mesh: the border has to stay put through simplification.
	TestMesh make_grid(uint32_t n)
	{
		TestMesh m;
		for (uint32_t y = 0; y <= n; y++)
			for (uint32_t x = 0; x <= n; x++)
				m.vertices.push_back(make_vertex(float(x), 0, float(y), 0, 1, 0, float(x) / n, float(y) / n));
		for (uint32_t y = 0; y < n; y++)
			for (uint32_t x = 0; x < n; x++)
			{
				uint32_t a = y * (n + 1) + x, b = a + 1, c = a + n + 1, d = c + 1;
				m.indices.insert(m.indices.end(), { a, c, b, b, c, d });
			}
		return m;
	}

	Quanta::Mesh build(const TestMesh& m)
	{
		return BuildQuanta(m.indices.data(), static_cast<uint32_t>(m.indices.size()), m.vertices.data(), static_cast<uint32_t>(m.vertices.size()));
	}
}

export namespace Test
{
	TEST(Quanta, SphereIsConsistent)
	{
		TestMesh sphere = make_sphere(256, 128);
		Quanta::Mesh mesh = build(sphere);
		ASSERT_EQ(std::string(), Quanta::validate(mesh));
		ASSERT_EQ(uint32_t(sphere.indices.size() / 3), mesh.original_triangle_count);
	}

	TEST(Quanta, OpenGridIsConsistent)
	{
		TestMesh grid = make_grid(200);
		Quanta::Mesh mesh = build(grid);
		ASSERT_EQ(std::string(), Quanta::validate(mesh));
	}

	// Ray tracing builds its BLAS from one cut: with room for everything it is the original triangles.
	TEST(Quanta, CutWithRoomIsTheOriginal)
	{
		TestMesh sphere = make_sphere(256, 128);
		Quanta::Mesh mesh = build(sphere);

		Quanta::CutGeometry cut;
		ASSERT_TRUE(Quanta::build_cut(mesh, 100000000u, cut));
		ASSERT_EQ(uint32_t(sphere.indices.size() / 3), uint32_t(cut.indices.size() / 3));
	}

	// A smaller budget gives a coarser cut that still closes: every edge of the sphere has exactly two triangles
	// (by position, so the seam and the lod borders count), which is what keeps rays from leaking between clusters.
	TEST(Quanta, CutFitsTheBudgetAndStaysClosed)
	{
		TestMesh sphere = make_sphere(256, 128);
		Quanta::Mesh mesh = build(sphere);

		Quanta::CutGeometry cut;
		ASSERT_TRUE(Quanta::build_cut(mesh, 6000u, cut));

		const uint32_t triangles = uint32_t(cut.indices.size() / 3);
		ASSERT_TRUE(triangles > 0u);
		ASSERT_TRUE(triangles < uint32_t(sphere.indices.size() / 3));
		ASSERT_TRUE(triangles <= 6000u * 3u);

		// The sphere's own seam and poles are not closed by position (sin(2 pi) is not 0 in a float), so the cut is
		// compared with the original geometry: it must not open anything more.
		auto open_edges = [](const Quanta::CutGeometry& geometry)
		{
			using Position = std::array<float, 3>;
			std::map<std::pair<Position, Position>, int> edges;
			auto position = [&](uint32_t i) { const auto& p = geometry.vertices[i].position; return Position{ p.x, p.y, p.z }; };
			for (size_t t = 0; t < geometry.indices.size(); t += 3)
				for (size_t e = 0; e < 3; e++)
				{
					Position a = position(geometry.indices[t + e]), b = position(geometry.indices[t + (e + 1) % 3]);
					if (a == b)
						continue;
					edges[a < b ? std::make_pair(a, b) : std::make_pair(b, a)]++;
				}

			int open = 0;
			for (auto& [edge, uses] : edges)
				open += uses != 2;
			return open;
		};

		Quanta::CutGeometry original;
		ASSERT_TRUE(Quanta::build_cut(mesh, 100000000u, original));
		ASSERT_TRUE(open_edges(cut) <= open_edges(original));
	}

	TEST(Quanta, HasCoarserLevelsAndRoots)
	{
		Quanta::Mesh mesh = build(make_sphere(256, 128));
		ASSERT_TRUE(mesh.max_depth > 0);
		ASSERT_TRUE(mesh.root_page_count >= 1);
		ASSERT_TRUE(mesh.pages.front().root);
	}

	// The point of paging: what must stay resident is a small part of the whole.
	TEST(Quanta, RootPagesAreASmallPart)
	{
		Quanta::Mesh mesh = build(make_sphere(256, 128));
		ASSERT_TRUE(mesh.pages.size() > 1);

		size_t total = 0, roots = 0;
		for (auto& page : mesh.pages)
		{
			total += page.data.size();
			if (page.root)
				roots += page.data.size();
		}
		ASSERT_TRUE(roots * 4 < total);
	}

	TEST(Quanta, FileRoundTrip)
	{
		Quanta::Mesh mesh = build(make_sphere(128, 64));
		std::vector<uint8_t> bytes = Quanta::serialize(mesh);

		Quanta::Mesh loaded;
		ASSERT_TRUE(Quanta::deserialize(bytes.data(), bytes.size(), loaded));
		ASSERT_EQ(std::string(), Quanta::validate(loaded));

		ASSERT_EQ(mesh.groups.size(), loaded.groups.size());
		ASSERT_TRUE(std::memcmp(mesh.groups.data(), loaded.groups.data(), mesh.groups.size() * sizeof(Quanta::Group)) == 0);
		ASSERT_EQ(mesh.nodes.size(), loaded.nodes.size());
		ASSERT_TRUE(std::memcmp(mesh.nodes.data(), loaded.nodes.data(), mesh.nodes.size() * sizeof(Quanta::Node)) == 0);
		ASSERT_EQ(mesh.pages.size(), loaded.pages.size());
		for (size_t p = 0; p < mesh.pages.size(); p++)
		{
			ASSERT_TRUE(mesh.pages[p].data == loaded.pages[p].data);
			ASSERT_TRUE(mesh.pages[p].groups == loaded.pages[p].groups);
			ASSERT_EQ(mesh.pages[p].root, loaded.pages[p].root);
		}
		ASSERT_EQ(mesh.root_page_count, loaded.root_page_count);
		ASSERT_EQ(mesh.original_triangle_count, loaded.original_triangle_count);
	}

	// Pages go to the file GDeflate-compressed where the backend can; the memory copy read back is the raw page.
	TEST(Quanta, FilePagesAreCompressed)
	{
		if (!HAL::gdeflate_supported())
			return;

		Quanta::Mesh mesh = build(make_sphere(128, 64));
		std::vector<uint8_t> bytes = Quanta::serialize(mesh);

		size_t raw = 0;
		for (auto& page : mesh.pages)
			raw += page.data.size();
		ASSERT_TRUE(bytes.size() < raw);

		Quanta::Mesh loaded;
		ASSERT_TRUE(Quanta::deserialize(bytes.data(), bytes.size(), loaded));
		size_t compressed_pages = 0;
		for (size_t p = 0; p < mesh.pages.size(); p++)
		{
			ASSERT_TRUE(mesh.pages[p].data == loaded.pages[p].data);
			compressed_pages += loaded.pages[p].file_size < loaded.pages[p].data.size();
		}
		ASSERT_TRUE(compressed_pages > 0);
	}

	TEST(Quanta, FileRejectsDamagedInput)
	{
		Quanta::Mesh mesh = build(make_sphere(64, 32));
		std::vector<uint8_t> bytes = Quanta::serialize(mesh);
		Quanta::Mesh out;

		ASSERT_FALSE(Quanta::deserialize(bytes.data(), 0, out));
		ASSERT_FALSE(Quanta::deserialize(bytes.data(), 16, out));
		ASSERT_FALSE(Quanta::deserialize(bytes.data(), bytes.size() / 2, out));
		ASSERT_FALSE(Quanta::deserialize(bytes.data(), bytes.size() - 1, out));

		std::vector<uint8_t> bad_magic = bytes;
		bad_magic[0] ^= 0xFF;
		ASSERT_FALSE(Quanta::deserialize(bad_magic.data(), bad_magic.size(), out));

		std::vector<uint8_t> bad_version = bytes;
		bad_version[4] ^= 0xFF;
		ASSERT_FALSE(Quanta::deserialize(bad_version.data(), bad_version.size(), out));
	}

	// The "quanta" entry of an asset file: next to other entries, with page positions that are real file offsets.
	TEST(Quanta, AssetPartitionRoundTrip)
	{
		const std::filesystem::path path = std::filesystem::temp_directory_path() / "quanta_partition_test.bin";

		Quanta::AssetPartition written;
		written.meshes.push_back(std::make_shared<Quanta::Mesh>(build(make_sphere(64, 32))));
		written.meshes.push_back(std::make_shared<Quanta::Mesh>(build(make_grid(80))));

		{
			FileDataStorage storage(path);
			storage.start_save();
			storage.put("asset", 42);   // something ahead of it, so the offsets are not just near zero
			storage.put("quanta", written);
			storage.save();
		}

		FileDataStorage storage(path);
		ASSERT_TRUE(storage.has("quanta"));

		Quanta::AssetPartition loaded;
		ASSERT_TRUE(storage.get("quanta", loaded));
		ASSERT_EQ(written.meshes.size(), loaded.meshes.size());

		std::ifstream file(path, std::ios::binary);
		for (size_t m = 0; m < written.meshes.size(); m++)
		{
			const Quanta::Mesh& a = *written.meshes[m];
			const Quanta::Mesh& b = *loaded.meshes[m];
			ASSERT_TRUE(b.parents_built);
			Quanta::Mesh with_bytes = b;
			ASSERT_TRUE(b.file == path);
			ASSERT_EQ(a.pages.size(), b.pages.size());

			for (size_t p = 0; p < b.pages.size(); p++)
			{
				ASSERT_TRUE(b.pages[p].file_size <= b.pages[p].size);
					ASSERT_TRUE(b.pages[p].data.empty());   // the page bytes stay in the file; read_page fetches them
					ASSERT_EQ(static_cast<uint32_t>(a.pages[p].data.size()), b.pages[p].size);
					ASSERT_TRUE(Quanta::read_page(b, static_cast<uint32_t>(p), with_bytes.pages[p].data));
					ASSERT_TRUE(a.pages[p].data == with_bytes.pages[p].data);
					ASSERT_TRUE(a.pages[p].parents == b.pages[p].parents);

				// What a DirectStorage request would read: the page's bytes at its offset in the file.
				std::vector<uint8_t> from_file(b.pages[p].file_size);
				file.seekg(b.pages[p].file_offset, std::ios::beg);
				file.read(reinterpret_cast<char*>(from_file.data()), from_file.size());
				if (b.pages[p].file_size == b.pages[p].size)
						ASSERT_TRUE(from_file == a.pages[p].data);
					else   // GDeflate-compressed in the file
					{
						std::vector<uint8_t> expanded(b.pages[p].size);
						ASSERT_TRUE(HAL::gdeflate_decompress(from_file.data(), from_file.size(), expanded.data(), expanded.size()));
						ASSERT_TRUE(expanded == a.pages[p].data);
					}
			}
		}
		file.close();
		std::filesystem::remove(path);
	}

	// A file written before Quanta existed has no entry; asking for it must not fail.
	TEST(Quanta, FileWithoutPartitionHasNone)
	{
		const std::filesystem::path path = std::filesystem::temp_directory_path() / "quanta_old_asset_test.bin";
		{
			FileDataStorage storage(path);
			storage.start_save();
			storage.put("asset", 42);
			storage.save();
		}

		FileDataStorage storage(path);
		ASSERT_TRUE(storage.has("asset"));
		ASSERT_FALSE(storage.has("quanta"));
		std::filesystem::remove(path);
	}

	// One partition written again on its own (a new preview): the others, Quanta pages included, stay where they were.
	TEST(Quanta, ReplacedPartitionLeavesTheRest)
	{
		const std::filesystem::path path = std::filesystem::temp_directory_path() / "quanta_replace_partition_test.bin";

		Quanta::AssetPartition written;
		written.meshes.push_back(std::make_shared<Quanta::Mesh>(build(make_sphere(64, 32))));
		{
			FileDataStorage storage(path);
			storage.start_save();
			storage.put("editor", std::string("old"));
			storage.put("quanta", written);
			ASSERT_TRUE(storage.save());
		}

		Quanta::AssetPartition before;
		{
			FileDataStorage storage(path);
			ASSERT_TRUE(storage.get("quanta", before));
		}

		{
			FileDataStorage storage(path);
			ASSERT_TRUE(storage.replace("editor", std::string(10000, 'n')));
		}

		FileDataStorage storage(path);
		ASSERT_TRUE(storage.get<std::string>("editor") == std::string(10000, 'n'));

		Quanta::AssetPartition after;
		ASSERT_TRUE(storage.get("quanta", after));
		ASSERT_EQ(before.meshes.front()->pages.size(), after.meshes.front()->pages.size());
		for (uint32_t p = 0; p < after.meshes.front()->pages.size(); p++)
		{
			ASSERT_EQ(before.meshes.front()->pages[p].file_offset, after.meshes.front()->pages[p].file_offset);

			// A mesh loaded before the replace still reads its pages.
			std::vector<uint8_t> bytes;
			ASSERT_TRUE(Quanta::read_page(*before.meshes.front(), p, bytes));
			ASSERT_TRUE(bytes == written.meshes.front()->pages[p].data);
		}

		std::filesystem::remove(path);
	}

	// Resident-only upload: every page and both tables land in the shared GPU buffers where the CPU says they do.
	TEST(Quanta.Import, ResidencyUploadsPagesAndTables)
	{
		auto mesh = std::make_shared<Quanta::Mesh>(build(make_sphere(128, 64)));
		ASSERT_TRUE(mesh->pages.size() >= 1);

		auto& residency = Quanta::Residency::get();
		auto resident = residency.acquire(mesh);
		ASSERT_TRUE(residency.acquire(mesh) == resident);   // same mesh, same copy

		auto list = RenderSystem::get().get_device().get_queue(HAL::CommandListType::DIRECT)->get_free_list();
		list->begin(L"QuantaResidency");
		residency.prepare(list);

		// The pages sit in slots of the shared pool, not next to each other.
		std::vector<std::vector<uint>> page_dwords(mesh->pages.size());
		std::vector<uint> group_dwords, node_dwords;
		std::vector<std::future<bool>> pending;
		for (uint32_t p = 0; p < mesh->pages.size(); p++)
			pending.push_back(list->get_copy().read<uint>(residency.pages.buffer, residency.page_dword_offset(*resident, p), Quanta::dwords_per_page,
				[&, p](std::span<uint> r) { page_dwords[p].assign(r.begin(), r.end()); }));
		pending.push_back(list->get_copy().read<uint>(residency.groups.buffer, resident->group_offset() * Quanta::dwords_per_group, mesh->groups.size() * Quanta::dwords_per_group,
			[&](std::span<uint> r) { group_dwords.assign(r.begin(), r.end()); }));
		pending.push_back(list->get_copy().read<uint>(residency.nodes.buffer, resident->node_offset() * Quanta::dwords_per_node, mesh->nodes.size() * Quanta::dwords_per_node,
			[&](std::span<uint> r) { node_dwords.assign(r.begin(), r.end()); }));
		std::vector<uint> slot_dwords;
		pending.push_back(list->get_copy().read<uint>(residency.page_slots.buffer, resident->page_id_base(), mesh->pages.size(),
			[&](std::span<uint> r) { slot_dwords.assign(r.begin(), r.end()); }));
		list->execute_and_wait();
		for (auto& p : pending)
			p.wait();

		ASSERT_EQ(mesh->pages.size(), slot_dwords.size());
		for (size_t p = 0; p < mesh->pages.size(); p++)
			ASSERT_EQ(uint32_t(residency.page_dword_offset(*resident, static_cast<uint32_t>(p))), slot_dwords[p]);

		for (size_t p = 0; p < mesh->pages.size(); p++)
		{
			const auto& data = mesh->pages[p].data;
			ASSERT_EQ(size_t(Quanta::dwords_per_page), page_dwords[p].size());
			ASSERT_TRUE(std::memcmp(page_dwords[p].data(), data.data(), data.size()) == 0);
		}

		// The group records carry the page's dword offset in the shared buffer; the node's groups are global indices.
		ASSERT_EQ(mesh->groups.size() * Quanta::dwords_per_group, group_dwords.size());
		for (size_t g = 0; g < mesh->groups.size(); g++)
		{
			Quanta::Group gpu;
			std::memcpy(&gpu, &group_dwords[g * Quanta::dwords_per_group], sizeof(gpu));
			ASSERT_EQ(uint32_t(resident->page_id_base() + mesh->groups[g].page), gpu.page);
			ASSERT_EQ(uint32_t(resident->group_offset() + Quanta::family_first(mesh->groups[g].family)), Quanta::family_first(gpu.family));
			ASSERT_EQ(Quanta::family_count(mesh->groups[g].family), Quanta::family_count(gpu.family));
			ASSERT_EQ(mesh->groups[g].offset_in_page, gpu.offset_in_page);
			ASSERT_EQ(mesh->groups[g].lod_error, gpu.lod_error);
		}

		ASSERT_EQ(mesh->nodes.size() * Quanta::dwords_per_node, node_dwords.size());
		for (size_t n = 0; n < mesh->nodes.size(); n++)
		{
			Quanta::Node gpu;
			std::memcpy(&gpu, &node_dwords[n * Quanta::dwords_per_node], sizeof(gpu));
			ASSERT_EQ(uint32_t(resident->group_offset() + mesh->nodes[n].first_group), gpu.first_group);
			ASSERT_EQ(mesh->nodes[n].group_count, gpu.group_count);
		}
	}

	// A mesh loaded from an asset file has no page bytes in memory: the pages that reach the pool are read from the file.
	TEST(Quanta.Import, ResidencyReadsPagesFromTheAssetFile)
	{
		const std::filesystem::path path = std::filesystem::temp_directory_path() / "quanta_residency_file_test.bin";

		Quanta::AssetPartition written;
		written.meshes.push_back(std::make_shared<Quanta::Mesh>(build(make_sphere(128, 64))));
		{
			FileDataStorage storage(path);
			storage.start_save();
			storage.put("quanta", written);
			storage.save();
		}

		Quanta::AssetPartition loaded;
		{
			FileDataStorage storage(path);
			ASSERT_TRUE(storage.get("quanta", loaded));
		}
		auto mesh = loaded.meshes.front();
		const auto& original = *written.meshes.front();
		for (auto& page : mesh->pages)
			ASSERT_TRUE(page.data.empty());

		auto& residency = Quanta::Residency::get();
		auto resident = residency.acquire(mesh);

		auto list = RenderSystem::get().get_device().get_queue(HAL::CommandListType::DIRECT)->get_free_list();
		list->begin(L"QuantaResidencyFile");
		residency.prepare(list);

		std::vector<std::vector<uint>> page_dwords(mesh->pages.size());
		std::vector<std::future<bool>> pending;
		for (uint32_t p = 0; p < mesh->pages.size(); p++)
			pending.push_back(list->get_copy().read<uint>(residency.pages.buffer, residency.page_dword_offset(*resident, p), Quanta::dwords_per_page,
				[&, p](std::span<uint> r) { page_dwords[p].assign(r.begin(), r.end()); }));
		list->execute_and_wait();
		for (auto& p : pending)
			p.wait();

		for (size_t p = 0; p < mesh->pages.size(); p++)
		{
			const auto& data = original.pages[p].data;
			ASSERT_TRUE(std::memcmp(page_dwords[p].data(), data.data(), data.size()) == 0);
		}

		resident.reset();
		std::filesystem::remove(path);
	}

	// MeshAsset writes and reads its Quanta data through the asset-file hooks.
	TEST(Quanta.Import, AssetKeepsQuantaInItsFile)
	{
		const std::filesystem::path path = std::filesystem::temp_directory_path() / "quanta_mesh_asset_test.bin";

		auto asset = std::make_shared<MeshAsset>(L"resources/sphere.obj");
		ASSERT_FALSE(asset->quanta.empty());
		{
			FileDataStorage storage(path);
			storage.start_save();
			asset->save_partitions(storage);
			storage.save();
		}

		auto other = std::make_shared<MeshAsset>(L"resources/sphere.obj");
		other->quanta.clear();
		{
			FileDataStorage storage(path);
			other->load_partitions(storage, nullptr);
		}
		ASSERT_EQ(asset->quanta.size(), other->quanta.size());
		for (size_t i = 0; i < other->quanta.size(); i++)
		{
			Quanta::Mesh full = *other->quanta[i];   // the loaded mesh keeps its pages in the file
			for (uint32_t p = 0; p < full.pages.size(); p++)
				ASSERT_TRUE(Quanta::read_page(*other->quanta[i], p, full.pages[p].data));
			ASSERT_EQ(std::string(), Quanta::validate(full));
			ASSERT_EQ(asset->quanta[i]->groups.size(), other->quanta[i]->groups.size());
		}

		// Saved again over the file it was loaded from, the way AssetStorage::save does it. The pages are copied from the
		// old file without being read into memory; something bigger ahead of them moves them, and the live meshes follow.
		{
			std::vector<std::vector<uint64_t>> before(other->quanta.size());
			for (size_t i = 0; i < other->quanta.size(); i++)
				for (const auto& page : other->quanta[i]->pages)
					before[i].push_back(page.file_offset);

			FileDataStorage storage(path);
			storage.start_save();
			storage.put("asset", std::string(4096, 'x'));
			other->save_partitions(storage);

			std::unique_lock<std::shared_mutex> moving(FileDataStorage::relocation_mutex());
			other->before_replace();
			ASSERT_TRUE(storage.save());
			other->after_save(storage);

			for (size_t i = 0; i < other->quanta.size(); i++)
				for (size_t p = 0; p < other->quanta[i]->pages.size(); p++)
				{
					ASSERT_TRUE(other->quanta[i]->pages[p].data.empty());
					ASSERT_TRUE(other->quanta[i]->pages[p].file_offset != before[i][p]);
				}
		}
		for (const auto& entry : std::filesystem::directory_iterator(path.parent_path()))
			ASSERT_FALSE(entry.path().filename().string().starts_with(path.filename().string() + ".") && entry.path().extension() == ".tmp");
		for (size_t i = 0; i < other->quanta.size(); i++)
			for (uint32_t p = 0; p < other->quanta[i]->pages.size(); p++)
			{
				std::vector<uint8_t> bytes;
				ASSERT_TRUE(Quanta::read_page(*other->quanta[i], p, bytes));
				ASSERT_TRUE(bytes == asset->quanta[i]->pages[p].data);
			}
		{
			// And the file itself loads to the same pages.
			auto reloaded = std::make_shared<MeshAsset>(L"resources/sphere.obj");
			reloaded->quanta.clear();
			FileDataStorage storage(path);
			reloaded->load_partitions(storage, nullptr);
			ASSERT_EQ(asset->quanta.size(), reloaded->quanta.size());
			for (size_t i = 0; i < reloaded->quanta.size(); i++)
				for (uint32_t p = 0; p < reloaded->quanta[i]->pages.size(); p++)
				{
					std::vector<uint8_t> bytes;
					ASSERT_TRUE(Quanta::read_page(*reloaded->quanta[i], p, bytes));
					ASSERT_TRUE(bytes == asset->quanta[i]->pages[p].data);
				}
		}

		// An asset file saved before this existed: no entry, nothing loaded, no error.
		{
			FileDataStorage storage(path);
			storage.start_save();
			storage.put("asset", 42);
			storage.save();
		}
		other->quanta.clear();
		{
			FileDataStorage storage(path);
			other->load_partitions(storage, nullptr);
		}
		ASSERT_TRUE(other->quanta.empty());
		std::filesystem::remove(path);
	}

	// An imported mesh holds its pages in memory until its first save, which moves them into the file: from then on it
	// streams from there like a loaded one.
	TEST(Quanta.Import, FirstSaveMovesImportedPagesIntoTheFile)
	{
		const std::filesystem::path path = std::filesystem::temp_directory_path() / "quanta_mesh_first_save_test.bin";

		auto asset = std::make_shared<MeshAsset>(L"resources/sphere.obj");
		ASSERT_FALSE(asset->quanta.empty());

		std::vector<std::vector<std::vector<uint8_t>>> original(asset->quanta.size());
		for (size_t i = 0; i < asset->quanta.size(); i++)
		{
			ASSERT_TRUE(asset->quanta[i]->file.empty());
			for (const auto& page : asset->quanta[i]->pages)
				original[i].push_back(page.data);
		}

		{
			FileDataStorage storage(path);
			storage.start_save();
			storage.put("asset", 42);
			asset->save_partitions(storage);

			std::unique_lock<std::shared_mutex> moving(FileDataStorage::relocation_mutex());
			asset->before_replace();
			ASSERT_TRUE(storage.save());
			asset->after_save(storage);
		}

		for (size_t i = 0; i < asset->quanta.size(); i++)
		{
			const Quanta::Mesh& mesh = *asset->quanta[i];
			ASSERT_TRUE(mesh.file == path);
			for (uint32_t p = 0; p < mesh.pages.size(); p++)
			{
				ASSERT_TRUE(mesh.pages[p].data.empty());
				ASSERT_TRUE(mesh.pages[p].file_size != 0);

				std::vector<uint8_t> bytes;
				ASSERT_TRUE(Quanta::read_page(mesh, p, bytes));
				ASSERT_TRUE(bytes == original[i][p]);
			}
		}

		asset.reset();
		std::filesystem::remove(path);
	}

	// The importer builds Quanta next to the meshlets, and the same geometry goes into both.
	TEST(Quanta.Import, ImportBuildsQuantaForEveryMesh)
	{
		// The importer reports progress to the context's task, as MeshAsset's constructor sets up.
		auto context = std::make_shared<AssetLoadingContext>();
		context->loading_task = task_info_manager::get().create_task(L"quanta test");
		auto data = MeshData::get_resource("resources/sphere.obj", context);
		ASSERT_TRUE(data != nullptr);
		ASSERT_FALSE(data->meshes.empty());
		ASSERT_EQ(data->meshes.size(), data->quanta.size());

		for (size_t i = 0; i < data->meshes.size(); i++)
		{
			ASSERT_TRUE(data->quanta[i] != nullptr);
			ASSERT_EQ(std::string(), Quanta::validate(*data->quanta[i]));
			ASSERT_EQ(data->meshes[i].index_count / 3, data->quanta[i]->original_triangle_count);
		}
	}

	TEST(Quanta, SameInputSameOutput)
	{
		TestMesh sphere = make_sphere(64, 32);
		Quanta::Mesh a = build(sphere), b = build(sphere);
		ASSERT_EQ(a.groups.size(), b.groups.size());
		ASSERT_EQ(a.pages.size(), b.pages.size());
		for (size_t p = 0; p < a.pages.size(); p++)
			ASSERT_TRUE(a.pages[p].data == b.pages[p].data);
	}
}
