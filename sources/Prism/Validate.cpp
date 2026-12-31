import Core;

#include "Validate.h"
#include "Diagnostics.h"

namespace
{
	// Option names each declaration kind is allowed to carry. An option nothing
	// reads is not merely dead: a misspelled [SetupConditon] parses fine and
	// then silently drops the pass's condition, so the pass runs
	// unconditionally with no compile error anywhere.
	//
	// Every name here must be read by Main.cpp, Parsed.cpp or a template. Add
	// to it in the same change that adds the consumer. The exceptions are
	// marked "unread": used in .prism files as annotations, consumed by nothing.
	const std::set<std::string> pso_options = { "Template", "ExcludeVulkan" };
	// [Requires = X] on a ComputePSO/GraphicsPSO or one of its defines: the PSO
	// (or that permutation) is only built when the device supports X. Mesh
	// shaders need no tag -- a mesh/amplification stage implies it.
	// TiledDepth: sparse (tiled) depth textures -- VSM's atlas; AMD has none.
	const std::set<std::string> requires_values = { "Raytracing", "TiledDepth" };
	const std::set<std::string> resource_field_options = {
		"Always", "ArrayCount", "ClearValue", "Format", "MipCount", "Optional", "PrevFor", "Recreate", "RecreateFlags",
		"Size", "SkipEnablement", "Write",
		"Counted", // buffer gets a counter (StructuredDesc::counted)
	};

	const std::map<std::string, std::set<std::string>> KNOWN_OPTIONS = {
		// [Access] on a [raypayload] struct is its fields' default; see check_payload.
		// No [IndirectCommand]: indirect commands are fixed HAL types (SIG.ixx).
		// A command carrying slots can't be expressed on Vulkan -- see
		// meshrender.prism's DrawMeshCommand.
		{ "struct", { "Access", "Bind", "RenderTarget", "nobind", "raypayload", "serialize", "shader_only", "Template" } },
		{ "struct field", { "Access", "Auto", "Barrier", "DispatchSize", "dynamic", "Read", "Write" } },
		// [HLSL] is also the default; [CPP] (emit into the C++ struct) is not implemented yet.
		{ "function", { "HLSL" } },
		{ "render target", {} },
		{ "ComputePSO", { "Template", "ExcludeVulkan", "Requires" } },
		{ "GraphicsPSO", { "Template", "ExcludeVulkan", "Requires", "Base" /* unread */ } },
		{ "WorkgraphPSO", pso_options },
		{ "RaytracePSO", pso_options },
		{ "RaytraceRaygen", { "Bind" } },
		{ "RaytracePass", { "Bind" } },
		{ "shader", { "EntryPoint", "Erase", "Enable16bits" } },
		{ "define", { "CS", "PS", "VS", "GS", "FS", "HS", "MS", "AS", "rename", "type", "indirect", "Requires",
			"nullable" /* unread */ } },
		{ "PSO param", {} },
		{ "rtv", {} },
		{ "blend", {} },
		{ "workgraph node param", {} },
		{ "workgraph node output", { "MaxRecords" } },
		{ "view", { "SetupCondition", "RenderCondition", "Optional" } },
		{ "view field", resource_field_options },
		{ "PassNode", { "Compute", "Multiple", "PreSetup", "RenderCondition", "Required", "RunAlways", "SetupCondition", "Static" } },
		{ "PassNode field", resource_field_options },
		{ "pipeline entry", { "Async", "Async2", "Async3" } },
		{ "namespace", {} },
	};

	// Case-insensitive Levenshtein distance.
	size_t edit_distance(std::string_view a, std::string_view b)
	{
		std::vector<size_t> row(b.size() + 1);
		std::iota(row.begin(), row.end(), size_t(0));
		for (size_t i = 1; i <= a.size(); ++i)
		{
			size_t diag = row[0];
			row[0] = i;
			for (size_t j = 1; j <= b.size(); ++j)
			{
				size_t up = row[j];
				bool same = std::tolower((unsigned char)a[i - 1]) == std::tolower((unsigned char)b[j - 1]);
				row[j] = std::min({ row[j] + 1, row[j - 1] + 1, diag + (same ? 0 : 1) });
				diag = up;
			}
		}
		return row[b.size()];
	}

	std::optional<std::string> closest(const std::string& bad, const std::vector<std::string>& candidates)
	{
		// Loose enough for a typo or two, tight enough not to suggest an unrelated name.
		size_t limit = std::max<size_t>(2, bad.size() / 3);
		std::optional<std::string> best;
		size_t best_distance = limit + 1;
		for (const auto& c : candidates)
		{
			size_t d = edit_distance(bad, c);
			if (d < best_distance && c != bad)
			{
				best = c;
				best_distance = d;
			}
		}
		return best;
	}

	// An unknown name at `loc`: adds "did you mean" and a fix when a candidate is close.
	void unknown_name(const SourceLocation& loc, std::string message, const std::string& bad, const std::vector<std::string>& candidates)
	{
		if (auto best = closest(bad, candidates))
			diagnostics().error(loc, message + std::format("; did you mean '{}'?", *best), Diagnostics::Fix{ bad.size(), *best });
		else
			diagnostics().error(loc, std::move(message));
	}

	const SourceLocation& name_loc_of(const HaveName& n)
	{
		return n.name_loc.line ? n.name_loc : n.loc;
	}

	void check_options(const HaveOptions& holder, const std::string& kind, const std::string& owner_name)
	{
		auto known = KNOWN_OPTIONS.find(kind);
		std::vector<std::string> names;
		if (known != KNOWN_OPTIONS.end())
			names.assign(known->second.begin(), known->second.end());

		for (const auto& opt : holder.options)
		{
			if (known != KNOWN_OPTIONS.end() && known->second.count(opt.name))
				continue;

			unknown_name(name_loc_of(opt), std::format("unknown option [{}] on {} '{}'", opt.name, kind, owner_name), opt.name, names);
		}
	}

	template <class C>
	void check_duplicates(const C& container, const std::string& kind)
	{
		std::map<std::string, const ParsedType*> first;
		for (const auto& item : container)
		{
			auto [it, inserted] = first.emplace(item.name, &item);
			if (!inserted)
			{
				const auto& prev = it->second->loc;
				diagnostics().error(item, std::format("{} '{}' is already declared at {}({},{})",
					kind, item.name, prev.file, prev.line, prev.column));
			}
		}
	}

	// Logs name a PSO without its kind or namespace, so the name has to be unique across kinds too.
	void check_pso_names(const Parsed& parsed)
	{
		std::map<std::string, const ParsedType*> compute;
		for (const auto& pso : parsed.compute_pso)
			compute.emplace(pso.name, &pso);

		for (const auto& pso : parsed.graphics_pso)
			if (auto it = compute.find(pso.name); it != compute.end())
			{
				const auto& prev = it->second->loc;
				diagnostics().error(pso, std::format("GraphicsPSO '{}' has the name of the ComputePSO at {}({},{})",
					pso.name, prev.file, prev.line, prev.column));
			}
	}

	const Value* find_table_field(const Parsed& parsed, const std::string& table_name, const std::string& field, int depth = 0)
	{
		const Table* table = parsed.tables.find(table_name);
		if (!table || depth > 16)
			return nullptr;

		for (const auto& v : table->values)
			if (v.name == field)
				return &v;

		for (const auto& parent : table->parent)
			if (const Value* v = find_table_field(parsed, parent, field, depth + 1))
				return v;

		return nullptr;
	}

	const ViewParam* find_param(const std::list<ViewParam>& params, const std::string& name)
	{
		for (const auto& p : params)
			if (p.name == name)
				return &p;
		return nullptr;
	}

	void table_field_names(const Parsed& parsed, const std::string& table_name, std::vector<std::string>& out, int depth = 0)
	{
		const Table* table = parsed.tables.find(table_name);
		if (!table || depth > 16)
			return;
		for (const auto& v : table->values)
			out.push_back(v.name);
		for (const auto& parent : table->parent)
			table_field_names(parsed, parent, out, depth + 1);
	}

	std::vector<std::string> param_names(const View& owner)
	{
		std::vector<std::string> out;
		for (const auto& p : owner.params)
			out.push_back(p.name);
		if (owner.find_option("Multiple"))
			out.push_back("pass_index");
		return out;
	}

	// Mirrors condition_options in Main.cpp.
	const std::set<std::string> condition_options = { "SetupCondition", "RenderCondition", "Optional" };

	// Qualified names in a condition that are neither a Prism struct nor a Prism
	// enum and are known to be valid C++ in the generated pass code.
	const std::set<std::string> known_cpp_scopes = {
	};

	void check_condition(const Parsed& parsed, const Option& opt, const View& owner)
	{
		for (const auto& t : opt.value_atom.terms)
		{
			switch (t.kind)
			{
			case ExprTerm::Qualified:
				if (parsed.tables.find(t.owner))
				{
					if (!find_table_field(parsed, t.owner, t.text))
					{
						std::vector<std::string> fields;
						table_field_names(parsed, t.owner, fields);
						unknown_name(t.text_loc, std::format("[{}] on '{}': struct '{}' has no field '{}'",
							opt.name, owner.name, t.owner, t.text), t.text, fields);
					}
				}
				else if (const Enum* e = parsed.enums.find(t.owner))
				{
					bool found = std::any_of(e->values.begin(), e->values.end(), [&](const EnumValue& v) { return v.name == t.text; });
					if (!found)
					{
						std::vector<std::string> values;
						for (const auto& v : e->values)
							values.push_back(v.name);
						unknown_name(t.text_loc, std::format("[{}] on '{}': enum '{}' has no value '{}'",
							opt.name, owner.name, t.owner, t.text), t.text, values);
					}
				}
				else if (!known_cpp_scopes.count(t.owner))
				{
					std::vector<std::string> scopes;
					for (const auto& table : parsed.tables)
						scopes.push_back(table.name);
					for (const auto& e : parsed.enums)
						scopes.push_back(e.name);
					unknown_name(t.owner_loc, std::format("[{}] on '{}': '{}::{}' names no struct, enum or known C++ scope",
						opt.name, owner.name, t.owner, t.text), t.owner, scopes);
				}
				break;

			case ExprTerm::Member:
				if (t.owner != "data")
					diagnostics().error(t.owner_loc, std::format("[{}] on '{}': '{}.{}' -- only 'data.<field>' is available in a condition",
						opt.name, owner.name, t.owner, t.text));
				else if (!find_param(owner.params, t.text)
					&& !(t.text == "pass_index" && owner.find_option("Multiple"))) // implicit, see pass.jinja
					unknown_name(t.text_loc, std::format("[{}] on '{}': no field '{}'", opt.name, owner.name, t.text),
						t.text, param_names(owner));
				break;

			case ExprTerm::Function:
				if (t.text.rfind("exists(", 0) == 0 && t.text.back() == ')')
				{
					std::string field = t.text.substr(7, t.text.size() - 8);
					if (!find_param(owner.params, field))
						unknown_name(t.text_loc, std::format("[{}] on '{}': exists({}) names no field of this pass",
							opt.name, owner.name, field), field, param_names(owner));
				}
				break;

			default:
				break;
			}
		}
	}

	// A [Size]/[ArrayCount]/[MipCount] expression: every Owner::name must resolve
	// (a struct field, an enum value or a const) and every call must be a known
	// size function.
	void check_size_expression(const Parsed& parsed, const Option& opt, const std::string& where)
	{
		const std::string& o = opt.name;

		std::vector<std::string> functions;
		for (const auto& [name, cpp] : size_functions())
			functions.push_back(name);

		auto check_function = [&](const std::string& name, const SourceLocation& loc)
		{
			if (!size_functions().count(name))
				unknown_name(loc, std::format("[{}] on '{}': unknown function '{}'", o, where, name), name, functions);
		};

		for (const auto& t : opt.value_atom.terms)
		{
			switch (t.kind)
			{
			case ExprTerm::Qualified:
				if (parsed.tables.find(t.owner))
				{
					if (!find_table_field(parsed, t.owner, t.text))
					{
						std::vector<std::string> fields;
						table_field_names(parsed, t.owner, fields);
						unknown_name(t.text_loc, std::format("[{}] on '{}': struct '{}' has no field '{}'", o, where, t.owner, t.text),
							t.text, fields);
					}
				}
				else if (t.owner == "Constants")
				{
					if (!parsed.consts.find(t.text))
					{
						std::vector<std::string> consts;
						for (const auto& c : parsed.consts)
							consts.push_back(c.name);
						unknown_name(t.text_loc, std::format("[{}] on '{}': no const '{}'", o, where, t.text), t.text, consts);
					}
				}
				else if (!parsed.enums.find(t.owner))
				{
					std::vector<std::string> owners{ "Constants" };
					for (const auto& table : parsed.tables)
						owners.push_back(table.name);
					unknown_name(t.owner_loc, std::format("[{}] on '{}': '{}::{}' names no struct, enum or Constants",
						o, where, t.owner, t.text), t.owner, owners);
				}
				break;

			case ExprTerm::Call:
				check_function(t.text, t.text_loc);
				break;

			case ExprTerm::Function:
				check_function(t.text.substr(0, t.text.find('(')), t.text_loc);
				break;

			case ExprTerm::Member:
				diagnostics().error(t.owner_loc, std::format("[{}] on '{}': '{}.{}' -- a size can't depend on pass state",
					o, where, t.owner, t.text));
				break;

			default:
				break;
			}
		}
	}

	// The generator pastes these after "FrameGraph::ResourceFlags::" or
	// "HAL::Format::", so a bad name is otherwise a C++ compile error far from
	// the .prism line that caused it.
	void check_enum_option(const Option& opt, const std::string& where)
	{
		const auto& atom = opt.value_atom;
		const CppEnum* e = option_enum(opt.name, opt.loc.file);
		if (!e || atom.is_raw)
			return;

		if (e->names.empty())
		{
			static std::set<std::filesystem::path> reported;
			if (reported.insert(e->source).second)
				diagnostics().error(opt, std::format("[{}] values can't be checked: no {} enum found in {}",
					opt.name, e->cpp_name, std::filesystem::path(e->source).make_preferred().string()));
			return;
		}

		auto check = [&](const std::string& value, const SourceLocation& loc)
		{
			if (std::find(e->names.begin(), e->names.end(), value) == e->names.end())
				unknown_name(loc, std::format("[{}] on '{}': '{}' is not a {} value", opt.name, where, value, e->cpp_name),
					value, e->names);
		};

		if (!atom.values.empty())
		{
			if (opt.name == "Format")
				diagnostics().error(opt, std::format("[Format] on '{}' takes a single {} value", where, e->cpp_name));
			for (const auto& v : atom.values)
				check(v.expr, v.loc);
		}
		else if (!atom.owner_name.empty() || atom.terms.size() > 1)
			diagnostics().error(opt, std::format("[{}] on '{}' takes a bare {} name{}", opt.name, where, e->cpp_name,
				opt.name == "Format" ? "" : ", or several joined with |"));
		else
			check(atom.expr, atom.terms.empty() ? opt.loc : atom.terms.front().text_loc);
	}

	// [Access]/[Read]/[Write] on a [raypayload] struct and its fields: stage
	// names, every value field ending up with both sides (DXC requires a
	// qualifier on each field once payload qualifiers are on), and the generated
	// Create<Name>() being legal in the caller. Outside a payload the options are
	// errors.
	void check_payload(const Table& table)
	{
		const bool payload = table.find_option("raypayload") != nullptr;
		std::vector<std::string> stage_names;
		for (const auto& [name, dxr] : payload_stages())
			stage_names.push_back(name);

		auto check = [&](const Option& opt, const std::string& where)
		{
			if (!payload)
			{
				diagnostics().error(opt, std::format("[{}] on '{}': only a [raypayload] struct's fields have stage access", opt.name, where));
				return;
			}
			const auto& atom = opt.value_atom;
			if (option_flags(opt).empty())
			{
				diagnostics().error(opt, std::format("[{}] on '{}' takes stage names, e.g. [{} = ClosestHit | Caller]", opt.name, where, opt.name));
				return;
			}
			auto name_ok = [&](const std::string& n, const SourceLocation& loc)
			{
				if (!payload_stages().count(n))
					unknown_name(loc, std::format("[{}] on '{}': '{}' is not a stage (Caller, ClosestHit, Miss, AnyHit)", opt.name, where, n), n, stage_names);
			};
			if (!atom.values.empty())
				for (const auto& v : atom.values)
					name_ok(v.expr, v.loc);
			else
				name_ok(atom.expr, atom.terms.empty() ? opt.loc : atom.terms.front().text_loc);
		};

		if (const Option* o = table.find_option("Access"))
			check(*o, table.name);

		for (const auto& v : table.values)
		{
			for (const char* name : { "Access", "Read", "Write" })
				if (const Option* o = v.find_option(name))
					check(*o, table.name + "." + v.name);

			if (!payload || v.value_type == ValueType::Struct)
				continue;
			for (bool write : { false, true })
				if (payload_access(table, v, write).empty())
					diagnostics().error(name_loc_of(v), std::format("{}.{}: no {} stages -- give the struct or this field [Access = ...]",
						table.name, v.name, write ? "write" : "read"));
			auto w = payload_access(table, v, true);
			if (!v.expr.empty() && !w.empty() && std::find(w.begin(), w.end(), "Caller") == w.end())
				diagnostics().error(name_loc_of(v), std::format("{}.{} has a default, which the generated Create{}() writes from the "
					"caller, so its write stages need Caller", table.name, v.name, table.name));
		}
	}

	// A namespace reopened in several blocks has one set of options: a block
	// either repeats them exactly or writes none, so which block a member is in
	// can never change how it's treated.
	void check_namespaces(const Parsed& parsed)
	{
		auto text = [](const Namespace& n)
		{
			std::string s;
			for (const auto& o : n.options)
				s += "[" + o.name + "=" + o.value_atom.expr + "]";
			return s;
		};

		// A namespace becomes Table::<ns>, PSOS::<ns>, ..., so from inside any
		// generated body it hides a same-named outer scope: a namespace `HAL`
		// makes every `HAL::RWStructuredBuffer` in Table resolve to Table::HAL.
		// These are the scopes the templates qualify names with; a declaration
		// name counts too (Constants-style owners).
		static const std::set<std::string> reserved = {
			"Common", "Constants", "Context", "ContextField", "Core", "FrameGraph", "HAL", "HLSL", "Handlers",
			"IndirectCommands", "math", "PSO", "PSOS", "PSOSets", "PassID", "Passes", "Pipelines",
			"RT", "RTX", "ResourceFlags", "ResourceID", "SlotID", "Slots", "Table", "Tables",
			"Resources", "concurrency", "std",
		};
		std::set<std::string> declared;
		auto add = [&](const auto& container) { for (const auto& d : container) declared.insert(d.name); };
		add(parsed.tables); add(parsed.rt); add(parsed.compute_pso); add(parsed.graphics_pso);
		add(parsed.workgraph_pso); add(parsed.raytrace_pso); add(parsed.raytrace_pass); add(parsed.raytrace_gen);
		add(parsed.views); add(parsed.passes); add(parsed.pipelines); add(parsed.enums); add(parsed.consts);

		std::map<std::string, const Namespace*> with_options;
		for (const auto& n : parsed.namespaces)
		{
			if (reserved.count(n.name))
				diagnostics().error(name_loc_of(n), std::format("namespace '{}': the name is used by generated code "
					"(it would hide {}:: inside every generated type); pick another", n.name, n.name));
			else if (declared.count(n.name))
				diagnostics().error(name_loc_of(n), std::format("namespace '{}' has the same name as a declaration; "
					"generated code would mistake one for the other", n.name));

			check_options(n, "namespace", n.path);
			if (n.options.size() == 0)
				continue;

			auto [it, inserted] = with_options.emplace(n.path, &n);
			if (!inserted && text(*it->second) != text(n))
			{
				const auto& prev = it->second->loc;
				diagnostics().error(n, std::format("namespace '{}' is reopened with different options than at {}({},{}); "
					"write them on one block, or repeat them exactly", n.path, prev.file, prev.line, prev.column));
			}
		}
	}

	// Goes by declarations, not by namespace blocks: a file in Shadows/VSM opens
	// `Shadows` only to reach `Shadows::VSM`.
	void check_namespace_folders(const Parsed& parsed)
	{
		// A top-level namespace is one PSO set and one module Generated.<name>, which one project has to compile.
		std::map<std::string, const SourceLocation*> part_first;
		std::map<std::string, const SourceLocation*> parts;
		std::set<std::string> reported;   // namespace + file: one error per file, not per declaration
		auto check_part = [&](const auto& container)
		{
			for (const auto& d : container)
			{
				const std::string part = part_of(d.loc);
				if (part.empty())
				{
					diagnostics().error(name_loc_of(d), std::format("'{}': a .prism file has to be in a folder of sources/, "
						"whose project compiles what is generated from it", d.name));
					continue;
				}
				parts.emplace(part, &d.loc);

				const std::string top = d.ns.empty() ? "" : d.ns.substr(0, d.ns.find("::"));
				auto [it, inserted] = part_first.emplace(top, &d.loc);
				if (!inserted && part_of(*it->second) != part && reported.insert(top + d.loc.file).second)
					diagnostics().error(name_loc_of(d), std::format("'{}' is in {}, which sources/{} already uses, at {}({},{}); "
						"every part of the solution needs top-level namespaces of its own", d.name,
						top.empty() ? "no namespace" : "namespace '" + top + "'", part_of(*it->second),
						it->second->file, it->second->line, it->second->column));
			}
		};
		check_part(parsed.tables); check_part(parsed.slots); check_part(parsed.rt); check_part(parsed.compute_pso); check_part(parsed.graphics_pso);
		check_part(parsed.workgraph_pso); check_part(parsed.raytrace_pso); check_part(parsed.raytrace_pass); check_part(parsed.raytrace_gen);
		check_part(parsed.views); check_part(parsed.passes); check_part(parsed.pipelines); check_part(parsed.enums); check_part(parsed.consts);
		for (const auto& [part, loc] : parts)
			if (auto it = part_first.find(part); it != part_first.end())
				diagnostics().error(*it->second, std::format("namespace '{}' has the name of the folder sources/{}; module Generated.{} "
					"is taken by what that whole folder declares, pick another", part, part, part));

		auto folder = [](const SourceLocation& loc)
		{
			std::string s = std::filesystem::path(loc.file).parent_path().lexically_normal().generic_string();
			for (char& c : s)
				if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
			return s;
		};

		std::map<std::string, const SourceLocation*> first;
		auto check = [&](const auto& container)
		{
			for (const auto& d : container)
			{
				if (d.ns.empty())
					continue;
				auto [it, inserted] = first.emplace(d.ns, &d.loc);
				if (!inserted && folder(*it->second) != folder(d.loc) && reported.insert(d.ns + d.loc.file).second)
					diagnostics().error(name_loc_of(d), std::format("'{}' is in namespace '{}', which already has declarations in "
						"another folder, at {}({},{}); keep a namespace in one folder", d.name, d.ns,
						it->second->file, it->second->line, it->second->column));
			}
		};
		check(parsed.tables); check(parsed.slots); check(parsed.rt); check(parsed.compute_pso); check(parsed.graphics_pso);
		check(parsed.workgraph_pso); check(parsed.raytrace_pso); check(parsed.raytrace_pass); check(parsed.raytrace_gen);
		check(parsed.views); check(parsed.passes); check(parsed.pipelines); check(parsed.enums); check(parsed.consts);
	}

	// `const A = Constants::B * 2;`. A const is a constexpr in Constants.ixx, so it
	// can read only consts declared before it (C++ declaration order) and no
	// runtime state at all.
	void check_const_values(const Parsed& parsed)
	{
		std::vector<std::string> earlier;
		for (const auto& c : parsed.consts)
		{
			for (const auto& t : c.value_atom.is_raw ? std::list<ExprTerm>{} : c.value_atom.terms)
			{
				if (t.kind == ExprTerm::Qualified)
				{
					if (t.owner != "Constants")
						unknown_name(t.owner_loc, std::format("const '{}': '{}::{}' -- a const can only use Constants::",
							c.name, t.owner, t.text), t.owner, { "Constants" });
					else if (std::find(earlier.begin(), earlier.end(), t.text) == earlier.end())
					{
						if (parsed.consts.find(t.text))
							diagnostics().error(t.text_loc, std::format("const '{}': Constants::{} is declared after it", c.name, t.text));
						else
							unknown_name(t.text_loc, std::format("const '{}': no const '{}'", c.name, t.text), t.text, earlier);
					}
				}
				else if (t.kind == ExprTerm::Member)
					diagnostics().error(t.owner_loc, std::format("const '{}': '{}.{}' -- a const can't read pass state",
						c.name, t.owner, t.text));
				else if (t.kind == ExprTerm::Call || t.kind == ExprTerm::Function)
				{
					std::string name = t.text.substr(0, t.text.find('('));
					if (!size_functions().count(name))
					{
						std::vector<std::string> functions;
						for (const auto& [f, cpp] : size_functions())
							functions.push_back(f);
						unknown_name(t.text_loc, std::format("const '{}': unknown function '{}'", c.name, name), name, functions);
					}
				}
			}
			earlier.push_back(c.name);
		}
	}

	void check_view_fields(const Parsed& parsed, const View& owner)
	{
		for (const auto& opt : owner.options)
			if (condition_options.count(opt.name))
				check_condition(parsed, opt, owner);

		for (const auto& p : owner.params)
		{
			for (const auto& opt : p.options)
			{
				if (condition_options.count(opt.name))
					check_condition(parsed, opt, owner);
				check_enum_option(opt, owner.name + "." + p.name);
			}

			for (const char* name : { "Size", "ArrayCount", "MipCount" })
				if (const Option* o = p.find_option(name); o && !o->value_atom.is_raw)
					check_size_expression(parsed, *o, owner.name + "." + p.name);

			// [ClearValue] is baked into the desc the generated create/recreate call
			// builds, so it needs a texture this pass describes itself ([Size] or
			// [Format]); it is pasted into that desc as-is, hence a backtick expression.
			if (const Option* c = p.find_option("ClearValue"))
			{
				const std::string where = owner.name + "." + p.name;
				if (p.class_no_template != "Texture" && p.class_no_template != "TextureCube")
					diagnostics().error(*c, std::format("[ClearValue] on '{}': only a Texture or TextureCube has one, this is a {}",
						where, p.class_no_template));
				else if (!p.find_option("Size") && !p.find_option("Format"))
					diagnostics().error(*c, std::format("[ClearValue] on '{}': needs [Size]/[Format] -- only a texture this pass "
						"creates has a desc to put the value in", where));
				if (!c->value_atom.is_raw)
					diagnostics().error(*c, std::format("[ClearValue] on '{}' takes a backtick expression, "
						"e.g. [ClearValue = `vec4(0, 0, 0, 1)`]", where));
			}

			if (const View* view = parsed.views.find(p.class_no_template))
			{
				if (const Option* w = p.find_option("Write"))
				{
					auto check_leaf = [&](const std::string& leaf)
					{
						if (!leaf.empty() && !find_param(view->params, leaf))
							diagnostics().error(*w, std::format("[Write] on '{}.{}': view '{}' has no field '{}'",
								owner.name, p.name, view->name, leaf));
					};

					if (!w->value_atom.values.empty())
						for (const auto& v : w->value_atom.values)
							check_leaf(v.expr);
					else
						check_leaf(w->value_atom.expr);
				}
			}
		}
	}

	bool is_preprocessor_directive(std::string_view line)
	{
		static const std::array<std::string_view, 12> directives = {
			"include", "define", "undef", "if", "ifdef", "ifndef", "elif", "else", "endif", "pragma", "line", "error"
		};

		line.remove_prefix(1);
		while (!line.empty() && (line.front() == ' ' || line.front() == '\t'))
			line.remove_prefix(1);

		for (auto d : directives)
			if (line.starts_with(d) && (line.size() == d.size() || !std::isalnum((unsigned char)line[d.size()])))
				return true;
		return false;
	}

	// %{ }% blocks and function bodies are pasted into HLSL verbatim, so a
	// `# note` written out of .prism habit becomes an invalid preprocessor
	// directive. Without this the error surfaces only when the engine compiles
	// the shader at load time.
	void check_hlsl_text(const std::string& text, const SourceLocation& start, const std::string& owner_name)
	{
		std::istringstream lines(text);
		std::string line;
		size_t line_no = start.line; // the text starts on this line

		for (; std::getline(lines, line); ++line_no)
		{
			std::string_view trimmed = line;
			size_t indent = 0;
			while (!trimmed.empty() && (trimmed.front() == ' ' || trimmed.front() == '\t'))
			{
				trimmed.remove_prefix(1);
				++indent;
			}

			if (trimmed.starts_with('#') && !is_preprocessor_directive(trimmed))
				diagnostics().error(SourceLocation{ start.file, line_no, indent + 1 },
					std::format("'{}': this is HLSL, so a '#' line is a preprocessor directive, and this one is invalid; use // for comments",
						owner_name));
		}
	}

	// Also puts the shader's name into `path`, which until then is as written.
	void check_shader_path(Shader& s, const std::string& owner_name)
	{
		if (!s.path_quoted)
		{
			if (s.path_literal == "none" || s.path_literal == "null")
				diagnostics().error(s.path_loc, std::format("{}.{}: `{}` is now spelled `None`", owner_name, s.name, s.path_literal),
					Diagnostics::Fix{ s.path_literal.size(), "None" });
			else if (s.path_literal != "None")
				diagnostics().error(s.path_loc, std::format("{}.{}: shader must be a quoted path such as \"file.hlsl\" "
					"(the only bare word is `None`)", owner_name, s.name));
			return;
		}

		if (!s.path_literal.ends_with(".hlsl"))
		{
			diagnostics().error(s.path_loc, std::format("{}.{}: shader path \"{}\" must end with .hlsl", owner_name, s.name, s.path_literal));
			return;
		}

		const ShaderFile shader = shader_file(s.path_loc.file, s.path_literal);
		if (!shader.name.empty())
			s.path = shader.name.substr(0, shader.name.size() - 5);
		else if (!shader.moved_to.empty())
			diagnostics().error(s.path_loc, std::format("{}.{}: \"{}\" is written relative to the .prism file: \"{}\"",
				owner_name, s.name, s.path_literal, shader.moved_to), Diagnostics::Fix{ s.path_literal.size(), shader.moved_to });
		else if (shader.exists)
			diagnostics().error(s.path_loc, std::format("{}.{}: \"{}\" is in a folder that has no line in sources/shader_folders.txt",
				owner_name, s.name, s.path_literal));
		else if (!shader.file.empty())
			diagnostics().error(s.path_loc, std::format("{}.{}: no shader file \"{}\", neither relative to the .prism file nor in "
				"workdir/shaders", owner_name, s.name, s.path_literal));
	}

	void check_requires(const HaveOptions& holder, const std::string& owner_name)
	{
		const Option* req = holder.find_option("Requires");
		if (req && !requires_values.count(req->value_atom.expr))
			unknown_name(name_loc_of(*req), std::format("{}: unknown [Requires = {}]", owner_name, req->value_atom.expr),
				req->value_atom.expr, { requires_values.begin(), requires_values.end() });
	}

	template <class T>
	void check_pso(T& pso, const std::string& kind)
	{
		check_options(pso, kind, pso.name);
		check_requires(pso, pso.name);

		for (auto& s : pso.shaders)
		{
			check_options(s, "shader", pso.name + "." + s.name);
			check_shader_path(s, pso.name);
		}

		for (const auto& d : pso.defines)
		{
			check_options(d, "define", pso.name + "." + d.name);
			check_requires(d, pso.name + "." + d.name);
		}

		if constexpr (std::is_base_of_v<ParamHolder, T>)
			for (const auto& p : pso.params)
				check_options(p, "PSO param", pso.name);
	}

	void check_slots(const Parsed& parsed)
	{
		std::map<std::string, const Slot*> taken;
		std::vector<std::string> names;
		for (const auto& s : parsed.slots)
		{
			names.push_back(s.name);
			if (s.expr.empty() || s.expr.size() > 2 || s.expr.find_first_not_of("0123456789") != std::string::npos)
				diagnostics().error(name_loc_of(s), std::format("slot '{}': '{}' is not the number of a root constant", s.name, s.expr));
			else if (auto [it, inserted] = taken.emplace(s.expr, &s); !inserted)
				diagnostics().error(name_loc_of(s), std::format("slot '{}': root constant {} is already slot '{}', at {}({},{})",
					s.name, s.expr, it->second->name, it->second->loc.file, it->second->loc.line, it->second->loc.column));
		}

		for (const auto& t : parsed.tables)
		{
			const Option* bind = t.find_option("Bind");
			if (bind && (!bind->value_atom.owner_name.empty() || !parsed.slots.find(bind->value_atom.expr)))
				unknown_name(name_loc_of(*bind), std::format("struct '{}': [Bind = {}] names no slot", t.name, bind->value_atom.expr),
					bind->value_atom.expr, names);
		}
	}

	template <class T>
	void check_rtx_bind(const Parsed& parsed, const T& item, const std::string& kind)
	{
		const Option* bind = item.find_option("Bind");
		if (!bind)
			diagnostics().error(item, std::format("{} '{}' has no [Bind = <RaytracePSO>]", kind, item.name));
		else if (!parsed.raytrace_pso.find(bind->value_atom.expr))
			diagnostics().error(*bind, std::format("{} '{}': [Bind = {}] names no RaytracePSO", kind, item.name, bind->value_atom.expr));
	}
}

static std::filesystem::path checkout_root(const std::string& sig_file)
{
	std::error_code ec;
	for (auto p = std::filesystem::absolute(sig_file, ec).parent_path(); !p.empty() && p != p.root_path(); p = p.parent_path())
		if (std::filesystem::is_directory(p / "workdir" / "shaders", ec))
			return p;
	return {};
}

ShaderFile shader_file(const std::string& prism_file, const std::string& written)
{
	const auto root = checkout_root(prism_file);
	if (root.empty() || written.empty())
		return {};

	std::error_code ec;
	const auto shaders = root / "workdir" / "shaders";
	const auto here = std::filesystem::absolute(prism_file, ec).parent_path();
	MountedFolders moved(read_folder_list(root / "sources" / "shader_folders.txt"));

	ShaderFile result{ (here / written).lexically_normal() };
	if (std::filesystem::is_regular_file(result.file, ec))
	{
		result.exists = true;
		const auto in_shaders = result.file.lexically_relative(shaders).generic_string();
		result.name = in_shaders.starts_with("..") ? moved.name_of(result.file) : in_shaders;
	}
	else if (std::filesystem::is_regular_file(shaders / written, ec))
	{
		result.exists = true;
		result.file = (shaders / written).lexically_normal();
		result.name = std::filesystem::path(written).lexically_normal().generic_string();
	}
	else if (auto file = moved.disk_path(written); !file.empty())
		result.moved_to = file.lexically_relative(here).generic_string();

	return result;
}

std::vector<std::string> shader_paths(const std::string& prism_file)
{
	const auto root = checkout_root(prism_file);
	if (root.empty())
		return {};

	std::error_code ec;
	const auto here = std::filesystem::absolute(prism_file, ec).parent_path();
	std::set<std::string> paths;
	auto add = [&](const std::filesystem::directory_entry& entry, const std::filesystem::path& base)
	{
		if (entry.is_regular_file() && entry.path().extension() == ".hlsl")
			paths.insert(entry.path().lexically_relative(base).generic_string());
	};

	for (const auto& entry : read_folder_list(root / "sources" / "shader_folders.txt"))
		for (const auto& file : std::filesystem::directory_iterator(entry.folder, ec))
			add(file, here);

	const auto shaders = root / "workdir" / "shaders";
	for (const auto& file : std::filesystem::recursive_directory_iterator(shaders, ec))
		add(file, shaders);

	return { paths.begin(), paths.end() };
}

// The enumerator names between the braces following `header`. Enough for the
// plain enums this reads: no nested braces, comments allowed, `= value` ignored.
static std::vector<std::string> read_cpp_enum(const std::filesystem::path& file, const std::string& header)
{
	std::ifstream f(file, std::ios::binary);
	std::string text(std::istreambuf_iterator<char>{f}, {});

	size_t at = text.find(header);
	if (at == std::string::npos) return {};
	size_t open = text.find('{', at);
	size_t close = open == std::string::npos ? open : text.find('}', open);
	if (close == std::string::npos) return {};
	std::string body = text.substr(open + 1, close - open - 1);

	std::string code;
	for (size_t i = 0; i < body.size(); ++i)
	{
		if (body.compare(i, 2, "//") == 0)
			i = std::min(body.find('\n', i), body.size()) - 1;
		else if (body.compare(i, 2, "/*") == 0)
			i = std::min(body.find("*/", i), body.size() - 2) + 1;
		else
			code += body[i];
	}

	std::vector<std::string> names;
	std::stringstream entries(code);
	for (std::string entry; std::getline(entries, entry, ',');)
	{
		auto is_ident = [](char c) { return std::isalnum((unsigned char)c) || c == '_'; };
		auto begin = std::find_if(entry.begin(), entry.end(), is_ident);
		auto end = std::find_if_not(begin, entry.end(), is_ident);
		if (begin != end)
			names.emplace_back(begin, end);
	}
	return names;
}

const CppEnum* option_enum(const std::string& option_name, const std::string& sig_file)
{
	struct Source { const char* cpp_name; const char* file; const char* header; };
	static const Source flags  = { "FrameGraph::ResourceFlags", "sources/RenderSystem/FrameGraph/FrameGraph.Base.ixx", "enum class ResourceFlags" };
	static const Source format = { "HAL::Format", "sources/HAL/HAL.Format.ixx", "enum Formats" };

	const Source* src = option_name == "Always" || option_name == "RecreateFlags" ? &flags
		: option_name == "Format" ? &format : nullptr;
	if (!src) return nullptr;

	// Keyed on the write time too: the language server lives for a whole VS
	// session, during which the enum can gain a value.
	struct Entry { std::filesystem::file_time_type time; CppEnum e; };
	static std::map<std::filesystem::path, Entry> cache;
	auto path = checkout_root(sig_file) / src->file;
	std::error_code ec;
	auto time = std::filesystem::last_write_time(path, ec);
	auto& entry = cache[path];
	if (entry.e.cpp_name.empty() || entry.time != time)
		entry = { time, CppEnum{ src->cpp_name, path, read_cpp_enum(path, src->header) } };
	return &entry.e;
}

const std::set<std::string>& known_options(const std::string& kind)
{
	static const std::set<std::string> none;
	auto it = KNOWN_OPTIONS.find(kind);
	return it != KNOWN_OPTIONS.end() ? it->second : none;
}

const std::map<std::string, std::string>& payload_stages()
{
	static const std::map<std::string, std::string> stages = {
		{ "Caller", "caller" }, { "ClosestHit", "closesthit" }, { "Miss", "miss" }, { "AnyHit", "anyhit" },
	};
	return stages;
}

std::vector<std::string> option_flags(const Option& opt)
{
	const auto& atom = opt.value_atom;
	if (atom.is_raw || !atom.owner_name.empty() || atom.terms.size() > 1)
		return {};
	std::vector<std::string> out;
	if (!atom.values.empty())
		for (const auto& v : atom.values)
			out.push_back(v.expr);
	else if (!atom.expr.empty())
		out.push_back(atom.expr);
	return out;
}

std::vector<std::string> payload_access(const Table& table, const Value& field, bool write)
{
	if (const Option* o = field.find_option(write ? "Write" : "Read")) return option_flags(*o);
	if (const Option* o = field.find_option("Access")) return option_flags(*o);
	if (const Option* o = table.find_option("Access")) return option_flags(*o);
	return {};
}

const std::map<std::string, std::string>& size_functions()
{
	static const std::map<std::string, std::string> functions = {
		{ "tiles", "math::divide_by_multiple" }, // tiles(v, n): n-sized tiles covering v, per component, rounded up
		{ "area",  "math::area" },             // area(v): element count of a grid of size v
		{ "ivec2", "ivec2" },                  // ivec2(w, h): a non-square 2D size
	};
	return functions;
}

std::vector<std::string> option_kinds(const std::string& option_name)
{
	std::vector<std::string> out;
	for (const auto& [kind, names] : KNOWN_OPTIONS)
		if (names.count(option_name))
			out.push_back(kind);
	return out;
}

void validate(Parsed& parsed)
{
	check_duplicates(parsed.tables, "struct");
	check_duplicates(parsed.slots, "slot");
	check_slots(parsed);
	check_duplicates(parsed.rt, "render target");
	check_duplicates(parsed.compute_pso, "ComputePSO");
	check_duplicates(parsed.graphics_pso, "GraphicsPSO");
	check_pso_names(parsed);
	check_duplicates(parsed.workgraph_pso, "WorkgraphPSO");
	check_duplicates(parsed.raytrace_pso, "RaytracePSO");
	check_duplicates(parsed.raytrace_gen, "RaytraceRaygen");
	check_duplicates(parsed.raytrace_pass, "RaytracePass");
	check_duplicates(parsed.views, "view");
	check_duplicates(parsed.passes, "PassNode");
	check_duplicates(parsed.pipelines, "Pipeline");
	check_duplicates(parsed.enums, "enum");
	check_duplicates(parsed.consts, "const");
	check_const_values(parsed);
	check_namespaces(parsed);
	check_namespace_folders(parsed);

	for (const auto& table : parsed.tables)
	{
		check_options(table, "struct", table.name);
		check_payload(table);
		for (const auto& v : table.values)
		{
			check_options(v, "struct field", table.name + "." + v.name);

			// Typed buffers compile to SPIR-V texel buffers, but the Vulkan bindless
			// heap holds only storage-buffer descriptors for buffers: the read is
			// undefined (NVIDIA: VK_ERROR_DEVICE_LOST, WRITE_INVALID).
			if (v.class_no_template == "Buffer" || v.class_no_template == "RWBuffer")
				diagnostics().error(name_loc_of(v), std::format("{}.{}: typed {}<{}> is not supported on Vulkan; "
					"use {}StructuredBuffer<{}> and bind the view's structured buffer",
					table.name, v.name, v.class_no_template, v.template_arg,
					v.class_no_template == "RWBuffer" ? "RW" : "", v.template_arg));
		}
		check_hlsl_text(table.inserted, table.hlsl_loc, table.name);
		for (const auto& f : table.functions)
		{
			check_options(f, "function", table.name + "." + f.name);
			check_hlsl_text(f.source.substr(f.source.find('{')), f.body_loc, table.name + "." + f.name);
		}
	}

	for (const auto& rt : parsed.rt)
		check_options(rt, "render target", rt.name);

	for (auto& pso : parsed.compute_pso)
		check_pso(pso, "ComputePSO");

	for (auto& pso : parsed.graphics_pso)
	{
		check_pso(pso, "GraphicsPSO");
		check_options(pso.rtv, "rtv", pso.name);
		check_options(pso.blend, "blend", pso.name);
	}

	for (auto& pso : parsed.workgraph_pso)
	{
		check_pso(pso, "WorkgraphPSO");
		for (const auto& node : pso.nodes)
		{
			for (const auto& p : node.params)
				check_options(p, "workgraph node param", pso.name + "." + node.name);
			for (const auto& out : node.outputs)
				check_options(out, "workgraph node output", pso.name + "." + node.name);
		}
	}

	for (auto& pso : parsed.raytrace_pso)
		check_pso(pso, "RaytracePSO");

	for (auto& gen : parsed.raytrace_gen)
	{
		check_pso(gen, "RaytraceRaygen");
		check_rtx_bind(parsed, gen, "RaytraceRaygen");
	}

	for (auto& pass : parsed.raytrace_pass)
	{
		check_pso(pass, "RaytracePass");
		check_rtx_bind(parsed, pass, "RaytracePass");
	}

	for (const auto& view : parsed.views)
	{
		check_options(view, "view", view.name);
		for (const auto& p : view.params)
			check_options(p, "view field", view.name + "." + p.name);
		check_view_fields(parsed, view);
	}

	for (const auto& pass : parsed.passes)
	{
		check_options(pass, "PassNode", pass.name);
		for (const auto& p : pass.params)
			check_options(p, "PassNode field", pass.name + "." + p.name);
		check_view_fields(parsed, pass);
	}

	std::vector<std::string> pass_names;
	for (const auto& pass : parsed.passes)
		pass_names.push_back(pass.name);

	for (const auto& pipeline : parsed.pipelines)
	{
		check_duplicates(pipeline.entries, "pipeline entry");
		for (const auto& entry : pipeline.entries)
		{
			check_options(entry, "pipeline entry", pipeline.name + "." + entry.name);
			if (!parsed.passes.find(entry.name))
				unknown_name(name_loc_of(entry), std::format("Pipeline '{}' names unknown PassNode '{}'", pipeline.name, entry.name),
					entry.name, pass_names);
		}
	}
}
