export module Graphics:QuantaAsset;

import Core;
import :Quanta;

// The "quanta" entry of a mesh asset's file (see Asset::save_partitions): one Quanta::serialize blob per
// mesh of the asset. The blobs are plain bytes in the file, so loading records where each page sits
// (Page::file_offset), the way GPUBinaryData does for GPU buffers; a streamer can then have DirectStorage
// read a page straight from the asset file. Loading reads only the metadata in front of the pages (unless
// Quanta::set_keep_page_data(true)): the page bytes stay in the file until a page is loaded.

export namespace Quanta
{
	struct AssetPartition
	{
		std::vector<std::shared_ptr<Mesh>> meshes;
		// Set by a load that found the old layout (see below): the owner should have the asset saved again.
		bool old_layout = false;

		// Two layouts. The first field tells them apart: a mesh count for the old one, GroupedLayout for the current.
		//   old:      count, then per mesh: size, blob (metadata, then pages).
		//   grouped:  GroupedLayout, version, count, a BlobEntry per mesh, every mesh's metadata, every mesh's pages.
		// Loading needs only the metadata. In the old layout each mesh's metadata sits behind the previous mesh's pages,
		// which is one scattered read per mesh; grouped, it is one read for the whole asset.
		static constexpr uint32_t grouped_layout = 0xFFFFFFFFu;
		static constexpr uint32_t grouped_version = 1;

		struct BlobEntry
		{
			uint64_t size;       // the whole blob, as Quanta::serialize made it
			uint64_t metadata;   // its leading bytes that are stored with the metadata; the rest is with the pages
		};

		SERIALIZE()
		{
			uint32_t count = grouped_layout;
			ar& NVP(count);

			if constexpr (Archive::is_loading::value)
			{
				universal_context& context = cereal::get_user_data<universal_context>(ar);
				std::fstream* stream = context.template get_context<std::fstream*>();

				PROFILE(L"quanta_partition_serialize");
				const std::filesystem::path& file = context.template get_context<std::filesystem::path>();
				meshes.clear();

				if (count == grouped_layout)
				{
					uint32_t version = 0;
					ar& NVP(version);
					ar& NVP(count);
					if (version != grouped_version)
						throw std::runtime_error("unknown Quanta partition layout in asset file");

					std::vector<BlobEntry> entries(count);
					if (count)
						ar& NVP(cereal::binary_data(entries.data(), entries.size() * sizeof(BlobEntry)));

					uint64_t metadata_bytes = 0;
					uint64_t page_bytes = 0;
					for (const BlobEntry& entry : entries)
					{
						if (entry.metadata > entry.size)
							throw std::runtime_error("corrupt Quanta data in asset file");
						metadata_bytes += entry.metadata;
						page_bytes += entry.size - entry.metadata;
					}

					auto metadata = std::make_unique_for_overwrite<uint8_t[]>(metadata_bytes);
					{
						PROFILE(L"quanta_partition_read");
						if (metadata_bytes)
							ar& NVP(cereal::binary_data(metadata.get(), metadata_bytes));
					}

					const uint64_t pages_at = static_cast<uint64_t>(stream->tellg());
					const uint64_t metadata_at = pages_at - metadata_bytes;

					meshes.reserve(count);
					std::vector<uint8_t> whole;
					uint64_t metadata_cursor = 0;
					uint64_t page_cursor = 0;
					for (const BlobEntry& entry : entries)
					{
						const uint8_t* head = metadata.get() + metadata_cursor;
						const uint64_t tail = entry.size - entry.metadata;

						// Page offsets inside a blob count from its start. The blob's tail sits at pages_at + page_cursor,
						// so the position its start would have is that minus the head it is missing. A blob stored whole
						// (no tail) starts where its head is.
						const uint64_t blob_at = tail ? pages_at + page_cursor - entry.metadata : metadata_at + metadata_cursor;

						const uint8_t* bytes = head;
						uint64_t have = entry.metadata;
						if (Quanta::keep_page_data() && tail)
						{
							whole.resize(entry.size);
							std::memcpy(whole.data(), head, entry.metadata);
							stream->seekg(static_cast<std::streamoff>(pages_at + page_cursor));
							stream->read(reinterpret_cast<char*>(whole.data() + entry.metadata), static_cast<std::streamsize>(tail));
							if (stream->fail())
								throw std::runtime_error("corrupt Quanta data in asset file");
							bytes = whole.data();
							have = entry.size;
						}

						auto mesh = std::make_shared<Mesh>();
						{
							PROFILE(L"quanta_partition_deserialize");
							if (!Quanta::deserialize(bytes, have, *mesh, blob_at, Quanta::keep_page_data(), entry.size))
								throw std::runtime_error("corrupt Quanta data in asset file");
						}
						mesh->file = file;
						meshes.push_back(std::move(mesh));

						metadata_cursor += entry.metadata;
						page_cursor += tail;
					}

					stream->seekg(static_cast<std::streamoff>(pages_at + page_bytes));
					return;
				}

				old_layout = true;
				meshes.reserve(count);

				// Each mesh is a size field, then its blob (metadata, then the pages the load leaves in the file). One read of
				// Window bytes covers the size field and, for all but the largest meshes, the whole metadata: the stream is
				// then touched twice per mesh (that read and the seek over the pages) instead of five or six times. A mesh whose
				// metadata does not fit the window is read again at its own size. A window that runs past the end of the file
				// leaves a failed stream: the failure is cleared and every mesh is checked against the bytes it got.
				constexpr size_t window_size = 16 * 1024;
				auto window = std::make_unique_for_overwrite<uint8_t[]>(window_size);

				// For the metadata that outgrew the window: grown to the largest and never zero-filled.
				std::unique_ptr<uint8_t[]> buffer;
				size_t capacity = 0;
				auto reserve = [&](size_t bytes)
				{
					if (bytes > capacity)
					{
						buffer = std::make_unique_for_overwrite<uint8_t[]>(bytes);
						capacity = bytes;
					}
				};

				constexpr uint64_t unknown = std::numeric_limits<uint64_t>::max();
				uint64_t start = static_cast<uint64_t>(stream->tellg());   // where the next mesh's size field is
				uint64_t position = start;                                  // where the stream stands, or Unknown

				for (uint32_t i = 0; i < count; i++)
				{
					stream->read(reinterpret_cast<char*>(window.get()), static_cast<std::streamsize>(window_size));
					const size_t got = static_cast<size_t>(stream->gcount());
					if (stream->fail())
					{
						stream->clear();
						position = unknown;
					}
					else
						position = start + got;

					if (got < sizeof(uint64_t))
						throw std::runtime_error("corrupt Quanta data in asset file");

					uint64_t size = 0;
					std::memcpy(&size, window.get(), sizeof(size));
					const uint64_t offset = start + sizeof(size);
					const uint8_t* body = window.get() + sizeof(size);
					const size_t have = got - sizeof(size);

					uint64_t metadata = size;
					if (!Quanta::keep_page_data() && size >= Quanta::file_header_bytes)
					{
						if (have < Quanta::file_header_bytes)
							throw std::runtime_error("corrupt Quanta data in asset file");

						// An older file needs its page bytes to build the parent table: read it whole.
						bool needs_pages = false;
						uint64_t meta = 0;
						if (!Quanta::metadata_size(body, meta, needs_pages) || meta > size)
							throw std::runtime_error("corrupt Quanta data in asset file");
						if (!needs_pages)
							metadata = meta;
					}

					const uint8_t* bytes = body;
					if (metadata > have)
					{
						reserve(metadata);
						stream->seekg(static_cast<std::streamoff>(offset));
						stream->read(reinterpret_cast<char*>(buffer.get()), static_cast<std::streamsize>(metadata));
						if (stream->fail())
							throw std::runtime_error("corrupt Quanta data in asset file");
						position = offset + metadata;
						bytes = buffer.get();
					}

					auto mesh = std::make_shared<Mesh>();
					{
						PROFILE(L"quanta_partition_deserialize");
						if (!Quanta::deserialize(bytes, metadata, *mesh, offset, Quanta::keep_page_data(), size))
							throw std::runtime_error("corrupt Quanta data in asset file");
					}

					start = offset + size;
					if (position != start)
					{
						stream->seekg(static_cast<std::streamoff>(start));
						position = start;
					}

					mesh->file = file;
					meshes.push_back(std::move(mesh));
				}
			}
			else
			{
				uint32_t version = grouped_version;
				ar& NVP(version);
				count = static_cast<uint32_t>(meshes.size());
				ar& NVP(count);

				// The metadata of every mesh goes first, so each mesh is planned up front; the pages then go straight into
				// the archive one at a time. A page a loaded mesh left in its file is copied from there as stored, which
				// is why that file must not be replaced before this has run (AssetStorage::save writes to a temporary
				// file). Pages in memory are compressed here, and only those are held until the end.
				std::vector<Quanta::BlobPlan> plans;
				std::vector<BlobEntry> entries;
				{
					PROFILE(L"quanta_partition_plan");
					// Planning compresses the pages a mesh still has in memory (every page of a mesh just imported), one
					// 64 KB tile each: spread over the pool a slice of meshes at a time. Nothing is shared between meshes.
					constexpr size_t slice = 16;
					plans.resize(meshes.size());
					std::vector<std::future<void>> tasks;
					tasks.reserve(meshes.size() / slice + 1);
					for (size_t first = 0; first < meshes.size(); first += slice)
						tasks.emplace_back(thread_pool::get().enqueue(enqueue_options{ task_priority::High }, [this, &plans, first]()
						{
							PROFILE(L"quanta_partition_plan_slice");
							const size_t last = std::min(meshes.size(), first + slice);
							for (size_t i = first; i < last; i++)
								plans[i] = Quanta::plan_blob(*meshes[i]);
						}));

					// Every task is waited for before a failure is passed on: they write into `plans`.
					std::exception_ptr failure;
					for (auto& task : tasks)
					{
						try
						{
							task.get();
						}
						catch (...)
						{
							if (!failure)
								failure = std::current_exception();
						}
					}
					if (failure)
						std::rethrow_exception(failure);

					entries.reserve(meshes.size());
					for (const Quanta::BlobPlan& plan : plans)
						entries.push_back({ plan.size, plan.metadata.size() });
				}

				if (!entries.empty())
					ar& NVP(cereal::binary_data(entries.data(), entries.size() * sizeof(BlobEntry)));
				{
					PROFILE(L"quanta_partition_write_metadata");
					for (auto& plan : plans)
						if (!plan.metadata.empty())
							ar& NVP(cereal::binary_data(plan.metadata.data(), plan.metadata.size()));
				}

				{
					PROFILE(L"quanta_partition_write_pages");
					std::ifstream source;
					std::filesystem::path source_path;
					for (size_t i = 0; i < meshes.size(); i++)
					{
						if (source.is_open() && meshes[i]->file != source_path)
							source.close();
						source_path = meshes[i]->file;

						Quanta::write_blob_pages(*meshes[i], plans[i], source, [&](const uint8_t* bytes, size_t count)
						{
							ar& NVP(cereal::binary_data(bytes, count));
						});

						// Its compressed pages are written: no need to hold them while the next meshes are.
						plans[i] = {};
					}
				}
			}
		}
	};
}
