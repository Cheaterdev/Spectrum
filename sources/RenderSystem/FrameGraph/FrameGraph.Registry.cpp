module FrameGraph:Registry;

import Core;

namespace FrameGraph
{
	namespace
	{
		struct NameTable
		{
			std::vector<std::string_view> names;
			std::unordered_map<uint, uint> indices;   // id -> position in names

			// False if it is there already.
			bool add(uint id, std::string_view name)
			{
				auto [it, added] = indices.emplace(id, static_cast<uint>(names.size()));
				if (added)
					names.push_back(name);
				else if (names[it->second] != name)
					throw std::runtime_error(std::string(name) + " and " + std::string(names[it->second]) + " have the same id, rename one");
				return added;
			}

			uint get_index(uint id) const
			{
				auto it = indices.find(id);
				ASSERT(it != indices.end());
				return it->second;
			}
		};

		struct Registry
		{
			NameTable resources;
			NameTable passes;
			std::vector<PassInfo> pass_infos;
			std::vector<ContextField> fields;
		};

		// A function's static, not a global: the lists are globals of other files, which can be constructed first.
		Registry& registry()
		{
			static Registry r;
			return r;
		}

		uint find_field(std::string_view name)
		{
			const auto& fields = registry().fields;
			auto it = std::ranges::find(fields, name, &ContextField::name);
			ASSERT(it != fields.end());
			return static_cast<uint>(it - fields.begin());
		}

		std::vector<PassDeps> resolve_pass_deps()
		{
			std::vector<PassDeps> result;
			for (const auto& pass : registry().pass_infos)
			{
				auto& deps = result.emplace_back();
				for (auto name : pass.condition_fields) deps.condition_fields.push_back(find_field(name));
				for (auto name : pass.optional_fields) deps.optional_fields.push_back(find_field(name));
				deps.complete = pass.deps_complete;
			}
			return result;
		}

		// The names are resolved on first use, because a part's passes can name another part's fields.
		const std::vector<PassDeps>& all_pass_deps()
		{
			static const std::vector<PassDeps> deps = resolve_pass_deps();
			return deps;
		}

		std::vector<bool> find_graph_key_fields()
		{
			const auto& fields = registry().fields;
			std::vector<bool> result(fields.size(), false);
			for (const auto& deps : all_pass_deps())
			{
				// Which fields matter is unknown then, so all that can.
				if (!deps.complete)
				{
					result.assign(fields.size(), true);
					break;
				}
				for (uint i : deps.condition_fields) result[i] = true;
				for (uint i : deps.optional_fields) result[i] = true;
			}
			for (size_t i = 0; i < fields.size(); ++i)
				if (fields[i].desc_only)
					result[i] = false;
			return result;
		}
	}

	ResourceList::ResourceList(std::initializer_list<std::string_view> names)
	{
		for (auto name : names)
			registry().resources.add(std::to_underlying(make_resource_id(name)), name);
	}

	ContextFieldList::ContextFieldList(std::initializer_list<ContextField> fields)
	{
		for (const auto& field : fields)
		{
			auto& all = registry().fields;
			auto it = std::ranges::find(all, field.name, &ContextField::name);
			if (it == all.end())
				all.push_back(field);
			else
				it->desc_only &= field.desc_only;
		}
	}

	PassList::PassList(std::initializer_list<PassInfo> passes)
	{
		for (const auto& pass : passes)
			if (registry().passes.add(std::to_underlying(make_pass_id(pass.name)), pass.name))
				registry().pass_infos.push_back(pass);
			else
				throw std::runtime_error("pass " + std::string(pass.name) + " is declared twice");
	}

	uint get_resource_count() { return static_cast<uint>(registry().resources.names.size()); }
	uint get_resource_index(ResourceID id) { return registry().resources.get_index(std::to_underlying(id)); }
	uint get_pass_count() { return static_cast<uint>(registry().passes.names.size()); }
	uint get_pass_index(PassID id) { return registry().passes.get_index(std::to_underlying(id)); }

	const char* resource_id_name(ResourceID id)
	{
		const auto& resources = registry().resources;
		auto it = resources.indices.find(std::to_underlying(id));
		return it == resources.indices.end() ? "<invalid>" : resources.names[it->second].data();
	}

	std::span<const ContextField> get_context_fields() { return registry().fields; }

	bool is_graph_key_field(uint field)
	{
		static const std::vector<bool> key_fields = find_graph_key_fields();
		return key_fields[field];
	}

	const PassDeps& get_pass_deps(PassID id) { return all_pass_deps()[get_pass_index(id)]; }
}
