export module Graphics:Quanta;

import Core;

// Quanta: paged, streamable cluster geometry. This partition is the CPU-side format only (no GPU, no
// MeshAsset): a mesh is a cluster-LOD DAG cut into groups, each group a self-contained blob (its clusters'
// own vertices and triangles, not indices into a shared vertex buffer), and the blobs are packed into
// fixed-size pages. Pages are the unit that gets loaded and evicted; the group and hierarchy tables stay
// resident, so a group's LOD data is known even while its blob is not.
//
// The clusterlod build that fills this lives in QuantaBuilder.cpp (a plain TU, like MeshletGeneration.cpp).
// Pack / validate / merge_spheres are defined in Quanta.cpp, not inline: the plain TU that imports this
// module hit an internal compiler error in MSVC's module reader when it had to replay their bodies.

export namespace Quanta
{
	constexpr uint32_t bytes_per_page           = 256 * 1024;
	constexpr uint32_t max_cluster_vertices  = 64;
	constexpr uint32_t max_cluster_triangles = 124;
	constexpr uint32_t group_max_clusters    = 16;
	constexpr uint32_t node_max_groups       = 32;
	constexpr uint32_t blob_alignment       = 16;
	constexpr uint32_t invalid_index        = 0xFFFFFFFFu;

	// A "family" is the chunks one clusterlod group was split into: consecutive groups that share their LOD
	// data and are refined, drawn and paged in all-or-nothing, so the cut stays crack-free while pages stream.
	// Packed as first group | (count - 1) << 24 into one dword.
	constexpr uint32_t family_count_shift    = 24;
	constexpr uint32_t pack_family(uint32_t first, uint32_t count) { return first | ((count - 1) << family_count_shift); }
	constexpr uint32_t family_first(uint32_t family) { return family & ((1u << family_count_shift) - 1); }
	constexpr uint32_t family_count(uint32_t family) { return (family >> family_count_shift) + 1; }

	// What the vertex shaders read today (mesh_vertex_input): pos, normal, uv, tangent.
	struct Vertex
	{
		float3 position;
		float3 normal;
		float2 uv;
		float4 tangent;
	};
	static_assert(sizeof(Vertex) == 12 * sizeof(float));

	// Start of a group blob. Followed by ClusterHeader[cluster_count], then each cluster's vertices and
	// triangles at the offsets its header gives (bytes from the blob start).
	struct GroupHeader
	{
		uint32_t cluster_count;
		uint32_t size_bytes;
		uint32_t reserved[2];
	};

	struct ClusterHeader
	{
		uint32_t vertex_offset;
		uint32_t triangle_offset;
		uint32_t vertex_count;
		uint32_t triangle_count;
		float4   bounding_sphere;
		uint32_t normal_cone;      // meshopt s8 axis (xyz) and cutoff (w)
		uint32_t lod_level;
		float    refined_error;    // < 0: original geometry (the finest level)
		uint32_t refined_family;   // the finer family this cluster was simplified from (mesh-local groups), 0 if original
		float4   refined_sphere;
	};
	static_assert(sizeof(ClusterHeader) == 64);
	static_assert(std::is_trivially_copyable_v<GroupHeader> && std::is_trivially_copyable_v<ClusterHeader>);
	static_assert(std::is_trivially_copyable_v<Vertex>);

	// Resident record of one group (the LOD test needs it while the blob is paged out).
	struct Group
	{
		float4   lod_sphere;
		float4   refined_sphere;
		float    lod_error;        // FLT_MAX where nothing coarser exists: a root group
		float    refined_error;    // min over the clusters, negative if any is original geometry
		uint32_t cluster_count;
		uint32_t depth;            // 0 is the finest level
		uint32_t page;
		uint32_t offset_in_page;
		uint32_t size_bytes;
		uint32_t family;           // this group's own family (see pack_family); group indices are mesh-local in a Mesh
	};

	static_assert(std::is_trivially_copyable_v<Group>);

	// NodeMaxGroups consecutive groups. Enclosing sphere / max error / min refined error, so a node is only
	// skipped when every group under it would fail its own test.
	struct Node
	{
		float4   lod_sphere;
		float4   refined_sphere;
		float    lod_error;
		float    refined_error;
		uint32_t first_group;
		uint32_t group_count;
	};

	static_assert(std::is_trivially_copyable_v<Node>);

	struct Page
	{
		std::vector<uint8_t>  data;     // <= PageBytes; the runtime pads to PageBytes. Empty for a page of a loaded asset until read_page() fetches it
		uint32_t              size = 0; // bytes the page holds once expanded; data.size() while the bytes are in memory
		std::vector<uint32_t> groups;
		std::vector<uint32_t> parents;  // pages that must be shown before this one (see build_page_parents)
		bool                  root = false;  // holds a root group: pinned, never evicted

		uint32_t bytes() const { return data.empty() ? size : static_cast<uint32_t>(data.size()); }

		// Where these bytes sit in the asset file they were loaded from (Mesh::file), so a DirectStorage
		// request can read the page straight into the page pool. 0 / 0 for a mesh that was never loaded.
		// file_size < data.size() means the file holds the page GDeflate-compressed (DirectStorage expands it).
		uint64_t file_offset = 0;
		uint32_t file_size   = 0;
	};

	struct Mesh
	{
		std::vector<Group> groups;
		std::vector<Node>  nodes;
		std::vector<Page>  pages;

		uint32_t original_cluster_count  = 0;
		uint32_t original_triangle_count = 0;
		uint32_t max_depth               = 0;
		uint32_t root_page_count         = 0;

		std::filesystem::path file;      // the asset file the pages came from, empty if built in memory
		bool parents_built = false;      // Page::parents is filled in
	};

	struct ClusterInput
	{
		std::vector<uint32_t> unique_vertices;   // ids into the source vertex array
		std::vector<uint8_t>  triangles;         // 3 per triangle, indices into unique_vertices
		float4   bounding_sphere;
		uint32_t normal_cone = 0;
		uint32_t lod_level   = 0;
		float    refined_error = -1;
		float4   refined_sphere;
		uint32_t refined_family = 0;
	};

	struct GroupInput
	{
		std::vector<ClusterInput> clusters;      // <= GroupMaxClusters
		float4   lod_sphere;
		float    lod_error = 0;
		float4   refined_sphere;
		float    refined_error = -1;
		uint32_t depth = 0;
		uint32_t family = 0;
	};

	// Smallest sphere enclosing both.
	float4 merge_spheres(const float4& a, const float4& b);

	// Serializes every group into its blob, builds the hierarchy nodes over consecutive groups, and packs
	// the blobs into pages coarsest level first, so the pages holding root groups come first and are the
	// only ones pinned.
	Mesh pack(std::vector<GroupInput>&& inputs, const Vertex* vertices, uint32_t original_triangles);

	// Empty string when the mesh is consistent, otherwise the first problem found.
	std::string validate(const Mesh& mesh);

	struct GroupView
	{
		const GroupHeader*   header = nullptr;
		const ClusterHeader* clusters = nullptr;
		const uint8_t*       blob = nullptr;

		const Vertex*  vertices(uint32_t c) const { return reinterpret_cast<const Vertex*>(blob + clusters[c].vertex_offset); }
		const uint8_t* triangles(uint32_t c) const { return blob + clusters[c].triangle_offset; }
	};

	GroupView read_group(const Mesh& mesh, uint32_t group);

	// The on-disk form: header, the resident tables (groups, nodes, page directory), then the pages, each
	// 16-byte aligned at an offset the directory gives, so a streamer can read one page without the rest.
	// deserialize checks every size and offset and returns false on anything inconsistent.
	// base_file_offset is where `data` starts in the file it was read from: pages get their absolute
	// position from it.
	std::vector<uint8_t> serialize(const Mesh& mesh);

	// serialize() in two steps, for a writer that does not want the whole blob in memory: the metadata now, the pages
	// later through write_blob_pages(). A page whose bytes are still in the asset file the mesh was loaded from is not
	// read here at all: it is copied as stored (compressed or not), so saving a loaded asset neither expands nor
	// compresses anything. That file must stay readable until write_blob_pages() has run.
	struct BlobPlan
	{
		std::vector<uint8_t> metadata;   // the blob's leading bytes, up to its first page
		uint64_t size = 0;               // the whole blob

		struct PagePart
		{
			uint64_t blob_offset = 0;    // where the page starts in the blob
			uint32_t stored_size = 0;
			std::vector<uint8_t> bytes;  // the stored bytes, or empty: stored_size bytes at file_offset of Mesh::file
			uint64_t file_offset = 0;
		};
		std::vector<PagePart> pages;
	};
	BlobPlan plan_blob(const Mesh& mesh);

	// The rest of the blob, from metadata.size() to size, in order and in pieces. Throws if a page cannot be read back.
	// `file` is the stream the pages still in Mesh::file are read through, opened here on first use: the meshes of one
	// asset file can share one.
	void write_blob_pages(const Mesh& mesh, const BlobPlan& plan, std::ifstream& file, const std::function<void(const uint8_t*, size_t)>& write);

	// keep_pages false leaves Page::data empty (the page sizes and file positions are still set): `data` then only
	// has to cover metadata_size() bytes, and blob_size is the size of the whole blob the offsets are checked
	// against. A file older than the parent table needs the page bytes to build it, so it is read with keep_pages
	// whatever the caller asked (metadata_size reports it); the bytes are dropped again if keep_pages was false.
	bool deserialize(const uint8_t* data, size_t size, Mesh& out, uint64_t base_file_offset = 0, bool keep_pages = true, uint64_t blob_size = 0);

	// The first FileHeaderBytes bytes of a blob say how many bytes of metadata (everything before the pages) it has.
	constexpr size_t file_header_bytes = 48;
	bool metadata_size(const uint8_t* header, uint64_t& bytes, bool& needs_pages);

	// Fills Page::parents from the groups' family links. Needs the page bytes.
	void build_page_parents(Mesh& mesh);

	// Whether meshes loaded from an asset file keep their page bytes in memory (default: no, they are read back from
	// the file when a page is loaded). Set before loading.
	bool keep_page_data();
	void set_keep_page_data(bool keep);

	// The page's expanded bytes: from memory, or read (and expanded) from the asset file the mesh came from.
	bool read_page(const Mesh& mesh, uint32_t page, std::vector<uint8_t>& out);

	// One page to read ahead. `bytes` is as stored in the file until expand_page() turns it into the expanded page.
	struct PageFetch
	{
		const Mesh* mesh = nullptr;
		uint32_t page = 0;
		std::vector<uint8_t> bytes;
		bool ok = false;
	};

	// read_page() for many pages of the meshes that share one asset file: opens `file` once and reads the pages in
	// ascending file order, leaving them as stored (see expand_page). Sets `ok` on each; a page that cannot be read is not ok.
	void read_stored_pages(const std::filesystem::path& file, std::span<PageFetch* const> fetches);

	// Expands what read_stored_pages left in `fetch.bytes` (a no-op for a page stored raw); clears `ok` on failure.
	void expand_page(PageFetch& fetch);

	// Triangles for ray tracing: one level of detail for the whole mesh.
	struct CutGeometry
	{
		std::vector<Vertex>   vertices;   // welded: equal vertices of different clusters are one
		std::vector<uint32_t> indices;
		float                 error = 0;  // the threshold the cut was taken at, in the mesh's own units
	};

	// The crack-free cut of the DAG at one error threshold, the same test the draw makes per cluster (a cluster is in
	// the cut when its own error is within the threshold and its group's is not). The threshold is the smallest one that
	// leaves at most about `triangle_budget` triangles, so a mesh that fits the budget comes out as its original
	// geometry. The budget is judged from the resident group table alone; only the pages the cut touches are read.
	bool build_cut(const Mesh& mesh, uint32_t triangle_budget, CutGeometry& out);
}
