export module FrameGraph:Registry;

import Core;

export namespace FrameGraph
{
	class Graph;

	// The CRC32 of the name, like SlotID, so the .prism files of any part of the solution can declare passes and
	// resources without the FrameGraph knowing them. The same resource name in two parts is the same resource.
	enum class PassID : uint { None = 0 };
	enum class ResourceID : uint { None = 0 };

	constexpr PassID make_pass_id(std::string_view name) { return PassID{ operator""_crc32(name.data(), name.size()) }; }
	constexpr ResourceID make_resource_id(std::string_view name) { return ResourceID{ operator""_crc32(name.data(), name.size()) }; }

	// A field of a Table:: context that generated code reads.
	struct ContextField
	{
		std::string_view name;

		// Only a resource's [Size] or [Format] reads it, no condition. Those are recomputed when a stored plan is
		// replayed, so the field stays out of the plan's key: a plan per window size would be wasted.
		bool desc_only;

		uint64(*read)(Graph& graph);   // the value, or a hash of it: only ever compared with last frame's
	};

	// A PassNode, with the context fields its generated setup reads.
	struct PassInfo
	{
		std::string_view name;

		// What the pass's enable decision reads.
		std::vector<std::string_view> condition_fields;

		// What the [Optional] guards of its fields read. A change leaves the set of passes alone.
		std::vector<std::string_view> optional_fields;

		// False if a condition has a raw backtick part or names something that is not a context: the lists above may
		// miss a field then, so the pass counts as always changed.
		bool deps_complete;
	};

	// Prism generates one of each of these for every part of the solution that has passes, as globals: they are all
	// there before main() starts, and only read after that.
	struct ResourceList
	{
		ResourceList(std::initializer_list<std::string_view> names);
	};

	struct ContextFieldList
	{
		ContextFieldList(std::initializer_list<ContextField> fields);
	};

	struct PassList
	{
		PassList(std::initializer_list<PassInfo> passes);
	};

	// Registered resources and passes are also numbered from 0, for arrays.
	uint get_resource_count();
	uint get_resource_index(ResourceID id);
	const char* resource_id_name(ResourceID id);
	uint get_pass_count();
	uint get_pass_index(PassID id);

	std::span<const ContextField> get_context_fields();

	// Whether a change to this field can change the graph: some condition or [Optional] guard reads it.
	bool is_graph_key_field(uint field);

	struct PassDeps
	{
		std::vector<uint> condition_fields;   // indices in get_context_fields()
		std::vector<uint> optional_fields;
		bool complete;
	};
	const PassDeps& get_pass_deps(PassID id);

	template<class T>
	uint64 encode_context_field(const T& value)
	{
		if constexpr (std::is_enum_v<T> || std::is_integral_v<T>)
			return static_cast<uint64>(value);
		else
		{
			uint64 hash = 1469598103934665603ull;
			const auto bytes = reinterpret_cast<const unsigned char*>(&value);
			for (size_t i = 0; i < sizeof(T); ++i)
				hash = (hash ^ bytes[i]) * 1099511628211ull;
			return hash;
		}
	}
}
