import Core;
import jinja2cpp;
import cereal.json;

#include "Parsed.h"
#include "Parsing.h"
#include "Diagnostics.h"
#include "Validate.h"
#include "LSP.h"

static const std::string sources_path = "../../sources";
static const std::string shaders_path = "../../workdir/shaders";
static const std::string hlsl_path = shaders_path + "/autogen";


// Mirrors FrameGraph::WRITEABLE_FLAGS (sources/RenderSystem/FrameGraph/FrameGraph.Base.ixx).
// Prism can't include that C++ module, so keep these two lists in sync by hand -
// used to derive [Always=X] fields' write-ness for resource_accesses[].
static const std::set<std::string> writeable_flag_names = {
	"CopyDest", "UnorderedAccess", "RenderTarget", "DepthStencil"
};

// A PassNode field of one of these types is plain per-frame CPU state (e.g.
// an index a [Multiple] instance's own setup lambda writes for a later
// [Optional=...] guard to read), not a FrameGraph resource -- no Handlers::/
// ResourceID, not part of resource_accesses[]/resources_of().
static const std::set<std::string> primitive_scalar_types = {
	"int", "uint", "bool", "float"
};

using namespace jinja2;

void iterate_files(std::filesystem::path path, std::function<void(std::filesystem::path)> f)
{
	using namespace std::filesystem;

	recursive_directory_iterator dir(path), end;

	while (dir != end)
	{
		if (!is_directory(*dir))
			f(dir->path());

		++dir;
	}
}

jinja2::TemplateEnv global;

rapidjson::Document make_map(auto& p)
{
	std::stringstream s;
	{
		cereal::JSONOutputArchive archive(s);

		p.serialize(archive);
	}
	rapidjson::Document doc;

	auto str = s.str();
	doc.Parse(str.c_str());

	return doc;
}

class TemplatesLibrary
{
	std::map<std::wstring, jinja2::Template> templates;

public:
	explicit TemplatesLibrary(const std::string& dir)
	{
		iterate_files("templates/" + dir + "/", [this](std::filesystem::path path)
		{
			std::ifstream stream;
			stream.open(path);

			if (!stream.is_open())
				return;

			auto& tpl = templates[path.stem()];
			tpl = jinja2::Template(&global);
			tpl.Load(stream);

			stream.close();
		});
	}

	auto generate(const std::wstring& filename, const ValuesMap& params)
	{
		jinja2::Template& tpl = templates[filename];
		auto res = tpl.RenderAsString(params);

		if (res.has_value())
			return res.value();

		std::cout << res.error().ToString() << std::endl;
	}

	auto generate(const std::wstring& filename)
	{
		return generate(filename, ValuesMap{});
	}

	auto generate2(const std::wstring& filename, std::string name, auto& p)
	{
		auto dp = make_map(p);

		ValuesMap params = {
			{name, Reflect(dp)}
		};

		return generate(filename, params);
	}
};

// Options whose value is a boolean expression over contexts rather than a
// single name or flag set. Only these get rendered from ExprTerm; every other
// option keeps its existing single-atom code path (resolve_size_expr,
// resolve_flags_expr, ...) untouched, so this cannot regress them.
static const std::set<std::string> condition_options = {
	"SetupCondition", "RenderCondition", "Optional"
};

// Options that feed graph structure but whose value CANNOT be expressed as a
// set of context fields -- anything resolving a ResourceID at runtime, since
// there is no finite bit that represents "some arbitrary resource". A pass
// carrying one of these must report deps_complete = false, or it claims a
// provable dependency set while its resource set silently varies.
//
// Empty right now: [NeedDynamic] was the only member and UI_Render, its only
// user, moved to a declared field plus Graph::override_resource (ui.prism). Kept
// so that reintroducing such an option cannot quietly produce a lying mask.
static const std::set<std::string> unprovable_structural_options = {
};

// Full C++ names of the declarations generated code refers to by name, filled by
// set_namespace_text. Each is anchored: a table is Table::<qn>; an enum lives at
// global scope and is ::<qn>, because an unanchored Shadows::VSM::X written
// inside namespace Table would find Table::Shadows first and stop there.
static std::map<std::string, std::string> cpp_table_names, cpp_enum_names, cpp_const_names;

// A C++ type string with each table or enum name in it replaced by its full
// name: "HLSL::StructuredBuffer<Glyph>" -> "HLSL::StructuredBuffer<Table::UI::Text::Glyph>".
static std::string qualify_cpp_type(const std::string& type)
{
	std::string out;
	for (size_t i = 0; i < type.size();)
	{
		if (!std::isalpha((unsigned char)type[i]) && type[i] != '_')
		{
			out += type[i++];
			continue;
		}
		size_t e = i;
		while (e < type.size() && (std::isalnum((unsigned char)type[e]) || type[e] == '_')) ++e;
		std::string word = type.substr(i, e - i);
		bool qualified = i >= 2 && type.compare(i - 2, 2, "::") == 0;
		if (!qualified && cpp_table_names.count(word)) out += cpp_table_names[word];
		else if (!qualified && cpp_enum_names.count(word)) out += cpp_enum_names[word];
		else out += word;
		i = e;
	}
	return out;
}

// Renders one parsed expression back to C++ and records which Table:: contexts
// it read.
//
// Spacing is not cosmetic: single spaces around binary operators, none after a
// prefix '!' or inside parentheses, reproduces byte-for-byte what the
// hand-written backtick conditions produced. That is what makes "the generated
// setup functions are unchanged" a usable acceptance test for the migration --
// any difference in the output is a real difference in meaning, not whitespace.
static void render_expr(const Parsed& parsed, HaveExpr& e)
{
	// A backtick span is opaque C++: it may read contexts this function cannot
	// see, so the dependency set stops being provable. Say so rather than
	// reporting an empty/partial list a cache could trust.
	if (e.is_raw)
	{
		e.deps_complete = false;
		return;
	}

	if (e.terms.empty())
		return;

	std::string out;
	bool suppress_space = true; // no leading space

	auto append = [&](const std::string& s, bool tight_after)
	{
		if (!suppress_space && !out.empty() && s != ")" && s != ",")
			out += ' ';
		out += s;
		suppress_space = tight_after;
	};

	// tiles(...) -> math::divide_by_multiple(...) etc.; anything else unchanged.
	auto cpp_function = [](const std::string& name)
	{
		auto it = size_functions().find(name);
		return it != size_functions().end() ? it->second : name;
	};

	for (const auto& t : e.terms)
	{
		switch (t.kind)
		{
		case ExprTerm::Qualified:
			// Owner::name is a context field only if Owner is a Prism-declared
			// struct. Anything else (an enum value, a Constants:: entry) names
			// no runtime state, so it passes through and records no dependency.
			if (parsed.tables.find(t.owner))
			{
				append("builder.graph->get_context<" + qualify_cpp_type(t.owner) + ">()." + t.text, false);
				auto& ref = e.field_refs.emplace_back();
				ref.owner = t.owner;
				ref.field = t.text;
			}
			else if (t.owner == "Constants" && cpp_const_names.count(t.text))
				append(cpp_const_names[t.text], false);
			else
				append(qualify_cpp_type(t.owner) + "::" + t.text, false);
			break;

		case ExprTerm::Member:
			append(t.owner + "." + t.text, false);
			break;

		case ExprTerm::Function:
		{
			// exists(X) is sugar for the builder.exists(data.X) guard that
			// [Optional] uses constantly; it reads graph structure, not a
			// context, so it adds no field dependency.
			const std::string& fn = t.text;
			if (fn.rfind("exists(", 0) == 0)
				append("builder." + fn.substr(0, 7) + "data." + fn.substr(7), false);
			else
			{
				size_t paren = fn.find('(');
				append(cpp_function(fn.substr(0, paren)) + fn.substr(paren), false);
			}
			break;
		}

		case ExprTerm::Call:
			append(cpp_function(t.text) + "(", true);
			break;

		case ExprTerm::Op:
			// '!' and '(' bind tight to what follows; ')' and ',' to what precedes.
			append(t.text, t.text == "!" || t.text == "(");
			break;

		default:
			append(t.text, false);
			break;
		}
	}

	e.expr = out;
}

// Walks every condition-valued option on every pass and pass field and renders
// it. Runs after parsed.setup() so parsed.tables is complete across all .prism
// files -- a condition may name a context declared in a file parsed later.
static void render_condition_options(Parsed& parsed)
{
	auto do_options = [&](HaveOptions& holder)
	{
		for (auto& opt : holder.options)
			if (condition_options.count(opt.name))
				render_expr(parsed, opt.value_atom);
	};

	for (auto& pass : parsed.passes)
	{
		do_options(pass);
		for (auto& param : pass.params)
			do_options(param);
	}

	for (auto& view : parsed.views)
	{
		do_options(view);
		for (auto& param : view.params)
			do_options(param);
	}
}

// Whether a [Size] is one number (N -> an N x N texture) or a 2D vector. Vectors
// come from ivec2(...) and from vector-typed struct fields (int2 frame_size);
// tiles() keeps its argument's shape and area() collapses it back to a number.
static bool size_is_scalar(const Parsed& parsed, const HaveExpr& e)
{
	if (e.is_raw)
		return false;

	auto vector_field = [&](const std::string& owner, const std::string& field)
	{
		std::function<bool(const Table*)> find = [&](const Table* t) -> bool
		{
			if (!t) return false;
			for (const auto& v : t->values)
				if (v.name == field)
					return !v.class_no_template.empty() && std::isdigit((unsigned char)v.class_no_template.back());
			for (const auto& p : t->parent)
				if (find(parsed.tables.find(p))) return true;
			return false;
		};
		return find(parsed.tables.find(owner));
	};

	// Open calls and parentheses; a vector under an open area() doesn't count.
	std::vector<std::string> open;
	auto in_area = [&] { return std::find(open.begin(), open.end(), "area") != open.end(); };

	for (const auto& t : e.terms)
	{
		bool vector = false;
		if (t.kind == ExprTerm::Qualified)
			vector = vector_field(t.owner, t.text);
		else if (t.kind == ExprTerm::Function)
			vector = t.text.starts_with("ivec2(");
		else if (t.kind == ExprTerm::Call)
		{
			vector = t.text == "ivec2";
			open.push_back(t.text);
		}
		else if (t.kind == ExprTerm::Op && t.text == "(")
			open.push_back("(");
		else if (t.kind == ExprTerm::Op && t.text == ")" && !open.empty())
			open.pop_back();

		if (vector && !in_area())
			return false;
	}
	return true;
}

// [Size], [ArrayCount] and [MipCount] are rendered like conditions, so a Table::
// read lands in field_refs and Constants::X keeps its prefix (the listeners
// store it as owner_name + expr). A single literal or Owner::field renders to
// exactly what resolve_size_expr used to build from those. The leaf listeners
// also stamp owner_name and is_literal from whichever leaf came last; cleared
// here so templates and resolve_size_expr take the rendered expression as-is.
static void render_size_options(Parsed& parsed)
{
	auto do_params = [&](std::list<ViewParam>& params)
	{
		for (auto& param : params)
			for (auto& opt : param.options)
				if ((opt.name == "Size" || opt.name == "ArrayCount" || opt.name == "MipCount")
					&& !opt.value_atom.is_raw && !opt.value_atom.terms.empty())
				{
					render_expr(parsed, opt.value_atom);
					opt.value_atom.is_literal = false;
					opt.value_atom.owner_name.clear();
				}
	};

	for (auto& pass : parsed.passes)
		do_params(pass.params);
	for (auto& view : parsed.views)
		do_params(view.params);
}

// A declaration inside `namespace UI::Text { }` is generated as
// Table::UI::Text::Name in C++ (PSOS::..., Slots::... likewise) and referenced
// only by that full name. HLSL gets UI::Text::Name plus a flat
// `using UI::Text::Name;`, so shaders can keep the short name -- which is also
// why names stay unique across namespaces. The ns_* fields are markers, not the
// final text: GeneratedFile expands them into one namespace per line and indents
// what's between (layout_namespaces, Parsed.cpp), which a template can't do for
// a body it doesn't know the extent of.
static void set_namespace_text(Parsed& parsed)
{
	auto set = [](HaveName& d)
	{
		d.qn = d.ns.empty() ? d.name : d.ns + "::" + d.name;
		d.dqn = d.name;
		if (d.ns.empty())
			return;
		std::string dotted;
		for (size_t b = 0; b < d.ns.size();)
		{
			size_t e = d.ns.find("::", b);
			std::string part = d.ns.substr(b, e == std::string::npos ? std::string::npos : e - b);
			dotted += part + ".";
			b = e == std::string::npos ? d.ns.size() : e + 2;
		}
		d.dqn = dotted + d.name;
		d.ns_open = "/*@ns+" + d.ns + "*/";
		d.ns_close = "/*@ns-" + d.ns + "|" + d.name + "|*/";
		d.ns_braces = "/*@ns-" + d.ns + "||*/";
	};
	auto all = [&](auto& container) { for (auto& d : container) set(d); };
	all(parsed.tables);
	all(parsed.rt);
	all(parsed.compute_pso);
	all(parsed.graphics_pso);
	all(parsed.workgraph_pso);
	all(parsed.raytrace_pso);
	all(parsed.raytrace_pass);
	all(parsed.raytrace_gen);
	all(parsed.views);
	all(parsed.passes);
	all(parsed.pipelines);
	all(parsed.enums);
	all(parsed.consts);

	// A [shader_only] struct's C++ side is a hand-written HAL type at global scope
	// (e.g. DispatchArguments), not a generated Table:: one, so it keeps its name.
	for (const auto& t : parsed.tables)
		if (!t.find_option("shader_only"))
			cpp_table_names[t.name] = "Table::" + t.qn;
	for (const auto& e : parsed.enums) cpp_enum_names[e.name] = "::" + e.qn;
	for (const auto& c : parsed.consts) cpp_const_names[c.name] = "Constants::" + c.qn;
}

// Qualifies the type strings table.jinja pastes: cpp_type (field declarations)
// and qtype (a struct field's ::Compiled, an enum field's default value). Runs
// after parsed.setup(), which is what computes cpp_type.
static void qualify_field_types(Parsed& parsed)
{
	for (auto& t : parsed.tables)
		for (auto& v : t.values)
		{
			v.cpp_type = qualify_cpp_type(v.cpp_type);
			v.qtype = qualify_cpp_type(v.get_type());
		}
}

// Per [raypayload] field, its DXR qualifiers as HLSL text, "(closesthit,caller)",
// in the order the stages were listed. Per [nobind] struct with field defaults
// (`float4 color = 0;`), an HLSL `T CreateT()` returning a zero-filled T with
// the defaults applied, a struct-typed field whose type has one built by its
// own CreateX(). A function rather than initializers because HLSL has neither
// constructors nor default member values; [nobind] only because those are the
// value types shaders build -- a bound table's values come from its buffer,
// and a context struct's defaults are for its C++ side. validate() has already
// checked every name and that a payload's defaulted fields are caller-writable.
static void resolve_payloads(Parsed& parsed)
{
	auto stages = [](const std::vector<std::string>& names)
	{
		std::string out;
		for (const auto& n : names)
			out += (out.empty() ? "(" : ",") + payload_stages().at(n);
		return out.empty() ? out : out + ")";
	};

	std::map<std::string, bool> has_create;
	std::function<bool(const Table&)> needs_create = [&](const Table& t) -> bool
	{
		if (!t.find_option("nobind"))
			return false;
		if (auto it = has_create.find(t.name); it != has_create.end())
			return it->second;
		has_create[t.name] = false; // a struct can't contain itself, but don't recurse forever on bad input
		bool any = false;
		for (const auto& v : t.values)
			if (!v.expr.empty())
				any = true;
			else if (v.value_type == ValueType::Struct && !v.as_array)
				if (const Table* inner = parsed.tables.find(v.get_type()); inner && needs_create(*inner))
					any = true;
		return has_create[t.name] = any;
	};

	for (auto& t : parsed.tables)
	{
		if (t.find_option("raypayload"))
			for (auto& v : t.values)
				if (v.value_type != ValueType::Struct)
				{
					v.stage_read = stages(payload_access(t, v, false));
					v.stage_write = stages(payload_access(t, v, true));
				}

		if (!needs_create(t))
			continue;
		std::string body = "\t" + t.name + " result = (" + t.name + ")0;\n";
		for (const auto& v : t.values)
		{
			if (!v.expr.empty())
			{
				bool is_enum = parsed.enums.find(v.get_type()) != nullptr && v.expr.find("::") == std::string::npos;
				body += "\tresult." + v.name + " = " + (is_enum ? v.get_type() + "::" : "") + v.expr + ";\n";
			}
			else if (v.value_type == ValueType::Struct && !v.as_array)
				if (const Table* inner = parsed.tables.find(v.get_type()); inner && needs_create(*inner))
					body += "\tresult." + v.name + " = Create" + inner->name + "();\n";
		}
		t.hlsl_create = "\n\n" + t.name + " Create" + t.name + "()\n{\n" + body + "\treturn result;\n}";
	}
}

// RaytraceRaygen/RaytracePass ::ID must equal the item's position in its
// RaytracePSO's gens/passes list -- RTX_sig.ixx static_asserts it against the
// Typelist index. Counting per bound PSO over the merged model is what makes
// that hold regardless of which .prism file declares the item; a per-file
// counter gave a raygen in a second file ID 0, colliding with the first one.
static void assign_rtx_ids(Parsed& parsed)
{
	auto assign = [](auto& container)
	{
		std::map<std::string, int> next;
		for (auto& item : container)
			if (const Option* bind = item.find_option("Bind"))
				item.index = next[bind->value_atom.expr]++;
	};

	assign(parsed.raytrace_gen);
	assign(parsed.raytrace_pass);
}

int main(int argc, char** argv)
{
	if (argc > 1 && std::string_view(argv[1]) == "--lsp")
		return run_lsp();

	// `prismc --check a.prism b.prism`: parse only (no validation, nothing generated),
	// for working on the grammar.
	if (argc > 1 && std::string_view(argv[1]) == "--check")
	{
		for (int i = 2; i < argc; ++i)
		{
			try
			{
				parse(std::filesystem::path(argv[i]).wstring());
			}
			catch (std::exception& e)
			{
				diagnostics().error(::SourceLocation{ argv[i] }, e.what());
			}
		}

		diagnostics().print();
		return diagnostics().empty() ? 0 : 1;
	}

	std::map<std::string, ValuesList> user_lists;
	int result = 0;

	try
	{
		Parsed parsed;

		const auto prism_files = find_prism_files(sources_path);
		// Going on would remove every generated file as stale.
		if (prism_files.empty())
			throw std::runtime_error("no .prism files found under " + sources_path + "; run prismc from sources/Prism");

		for (const auto& filename : prism_files)
		{
			std::cout << filename.generic_string() << std::endl;
			auto p = parse(filename.wstring());

			// Stamp every top-level named item with its source .prism path so
			// templates can emit an autogenerated-from comment in the output.
			std::string sig_path = filename.lexically_relative("../..").generic_string();
			auto tag = [&](auto& container)
			{
				for (auto& item : container)
					item.source_file = sig_path;
			};
			tag(p.tables);
			tag(p.compute_pso);
			tag(p.graphics_pso);
			tag(p.workgraph_pso);
			tag(p.raytrace_pso);
			tag(p.rt);
			tag(p.views);
			tag(p.passes);
			tag(p.enums);

			parsed.merge(p);
		}

		auto fail_on_errors = [&]()
		{
			if (diagnostics().empty())
				return false;

			diagnostics().print();
			std::cout << diagnostics().count() << " error(s); nothing was generated." << std::endl;
			return true;
		};

		if (fail_on_errors())
			return 1;

		validate(parsed);

		if (fail_on_errors())
			return 1;

		assign_rtx_ids(parsed);
		set_namespace_text(parsed);
		parsed.setup();
		qualify_field_types(parsed);
		resolve_payloads(parsed);

		// Turns parsed condition terms into the C++ the templates paste, and
		// collects each condition's Table:: field dependencies on the way.
		render_condition_options(parsed);
		render_size_options(parsed);
		// `const A = Constants::B * 2;`: the listeners leave only the last leaf in
		// expr, so a multi-term value has to be rendered before constants.jinja
		// pastes it.
		for (auto& c : parsed.consts)
			if (!c.value_atom.is_raw && !c.value_atom.terms.empty())
				render_expr(parsed, c.value_atom);

		rapidjson::Document parsed_doc = make_map(parsed);

		jinja2::Value parsed_map = Reflect(parsed_doc);
		global.AddGlobal("parsed", parsed_map);
		global.AddGlobal("ValueType", ValuesMap{
							 {"CB", ValueType::CB}, {"SRV", ValueType::SRV}, {"UAV", ValueType::UAV},
							 {"SMP", ValueType::SMP}, {"Struct", ValueType::Struct}
						 });

		global.AddGlobal("get_name_for", jinja2::MakeCallable(
							 [&](const int& i)
							 {
								 return get_name_for((ValueType)i);
							 },
							 ArgInfo{"i"}
						 ));

		global.AddGlobal("create_list", jinja2::MakeCallable(
							 [&](const std::string& b)
							 {
								 auto& list = user_lists[b];
								 list.clear();
								 return list;
							 },
							 ArgInfo{"b"}
						 ));

		global.AddGlobal("get_list", jinja2::MakeCallable(
							 [&](const std::string& b)
							 {
								 auto& list = user_lists[b];

								 return list;
							 },
							 ArgInfo{"b"}
						 ));

		// Is this pipeline entry tagged [Async]? Placement is a per-pipeline
		// decision, so it lives on the entry rather than the PassNode. Resolved in
		// C++ because the template's view of an entry does not expose its options.
		global.AddGlobal("entry_is_async", jinja2::MakeCallable(
							 [&](const std::string& pipeline_name, const std::string& entry_name)
							 {
								 Pipeline* pipeline_ptr = parsed.pipelines.find(pipeline_name);
								 if (!pipeline_ptr) return false;

								 const PipelineEntry* entry = pipeline_ptr->entries.find(entry_name);
								 return entry && entry->find_option("Async") != nullptr;
							 },
							 ArgInfo{"pipeline"}, ArgInfo{"entry"}
						 ));

		// [Async2] / [Async3] pick an additional compute queue for this entry.
		// Both imply [Async]: the pass still needs PassFlags::Compute to leave
		// the direct queue at all.
		auto entry_has = [&](const std::string& pipeline_name, const std::string& entry_name, const char* opt)
		{
			Pipeline* pipeline_ptr = parsed.pipelines.find(pipeline_name);
			if (!pipeline_ptr) return false;

			const PipelineEntry* entry = pipeline_ptr->entries.find(entry_name);
			return entry && entry->find_option(opt) != nullptr;
		};

		global.AddGlobal("entry_is_async2", jinja2::MakeCallable(
							 [entry_has](const std::string& pipeline_name, const std::string& entry_name)
							 {
								 return entry_has(pipeline_name, entry_name, "Async2");
							 },
							 ArgInfo{"pipeline"}, ArgInfo{"entry"}
						 ));

		global.AddGlobal("entry_is_async3", jinja2::MakeCallable(
							 [entry_has](const std::string& pipeline_name, const std::string& entry_name)
							 {
								 return entry_has(pipeline_name, entry_name, "Async3");
							 },
							 ArgInfo{"pipeline"}, ArgInfo{"entry"}
						 ));

		global.AddGlobal("myappend", jinja2::MakeCallable(
							 [&](const std::string& list_name, const std::string& b)
							 {
								 auto& list = user_lists[list_name];

								 list.emplace_back(b);

								 return list;
							 },
							 ArgInfo{"a"}, ArgInfo{"b"}
						 ));

		global.AddGlobal("merge_lists", jinja2::MakeCallable(
							 [](const GenericList& a, const GenericList& b)
							 {
								 ValuesList list;
								 for (const auto& e : a)
									 list.emplace_back(e);

								 for (const auto& e : b)
									 list.emplace_back(e);

								 return list;
							 },
							 ArgInfo{"a"}, ArgInfo{"b"}
						 ));
							  global.AddGlobal("merge_lists3", jinja2::MakeCallable(
							 [](const GenericList& a, const GenericList& b, const GenericList& c)
							 {
								 ValuesList list;
								 for (const auto& e : a)
									 list.emplace_back(e);

								 for (const auto& e : b)
									 list.emplace_back(e);
									  for (const auto& e : c)
									 list.emplace_back(e);

								 return list;
							 },
							 ArgInfo{"a"}, ArgInfo{"b"}		   , ArgInfo{"c"}
						 ));
		global.AddGlobal("lowerize", jinja2::MakeCallable(
							 [](const std::string& name)
							 {
								 std::string lowcameled = name;
								 lowcameled[0] = std::tolower(lowcameled[0]);
								 return lowcameled;
							 },
							 ArgInfo{"name"}
						 ));

		global.AddGlobal("camel", jinja2::MakeCallable(
							 [](const std::string& name)
							 {
								 std::string lowcameled = name;
								 lowcameled[0] = std::toupper(lowcameled[0]);
								 return lowcameled;
							 },
							 ArgInfo{"name"}
						 ));

		global.AddGlobal("replace_start", jinja2::MakeCallable(
							 [](const std::string& a, const std::string& b, const std::string& c)
							 {
								 std::string res = a;

								 if (res.starts_with(b))
									 res.replace(0, b.size(), c);

								 return res;
							 },
							 ArgInfo{"a"}, ArgInfo{"b"}, ArgInfo{"c"}
						 ));

		// Names of the resources the passes declare, in declaration order.
		auto resources_of = [&](const std::vector<const Pass*>& passes)
		{
			std::vector<std::string> result;
			std::function<void(const std::list<ViewParam>&)> collect = [&](const std::list<ViewParam>& params)
			{
				for (const auto& p : params)
				{
					if (View* view = parsed.views.find(p.class_no_template))
						collect(view->params);
					else if (!primitive_scalar_types.contains(p.class_no_template) && std::ranges::find(result, p.name) == result.end())
						result.push_back(p.name);
				}
			};
			for (const Pass* pass : passes)
				collect(pass->params);
			return result;
		};

		// Shared source of truth for a pass's ordered (resource_id, write)
		// accesses. A leaf's write-ness comes from: its own [Write] if declared
		// directly, or the enclosing view usage's [Write] / [Write = {leaves...}]
		// if it's inside a view group. A recreate adds a trailing write on the
		// same id.
		auto compute_pass_accesses = [&](Pass* pass, std::vector<std::pair<std::string, bool>>& out)
		{
			std::function<void(const std::list<ViewParam>&, bool, const std::function<bool(const std::string&)>&)> rec;
			rec = [&](const std::list<ViewParam>& params, bool inside_view, const std::function<bool(const std::string&)>& parent_is_write)
			{
				for (const auto& p : params)
				{
					View* view = parsed.views.find(p.class_no_template);
					if (view)
					{
						// Build the write predicate for this view usage from its
						// [Write] option: a list -> membership; bare [Write] ->
						// whole view; absent -> nothing.
						const Option* w = p.find_option("Write");
						std::function<bool(const std::string&)> pred;
						if (!w)
						{
							pred = [](const std::string&) { return false; };
						}
						else
						{
							std::set<std::string> s;
							if (!w->value_atom.values.empty())
								for (const auto& v : w->value_atom.values) s.insert(v.expr);
							else if (!w->value_atom.expr.empty())
								s.insert(w->value_atom.expr);

							if (s.empty()) pred = [](const std::string&) { return true; };
							else            pred = [s](const std::string& n) { return s.count(n) > 0; };
						}
						rec(view->params, true, pred);
					}
					else if (primitive_scalar_types.count(p.class_no_template) > 0)
					{
						// Plain CPU-side state (e.g. a [Multiple] instance index) --
						// not a FrameGraph resource, not part of resource_accesses[].
					}
					else
					{
						// A leaf's own [Always=X] reflects the View's generic default
						// for a consumer that doesn't otherwise say -- but the
						// enclosing pass's own [Write=...] on THIS usage describes
						// what THIS pass specifically does, and must win: a leaf
						// marked [Always=Read] at the View level (the common case,
						// since most consumers only read it) is still a write for
						// whichever pass's own [Write={leaf,...}] actually creates
						// it. Checking [Always] first and ignoring parent_is_write
						// entirely for such leaves is what let a real producer like
						// AssetGBuffer get recorded as declaring a read on
						// GBuffer_Albedo, which it write-creates -- verify_declared_
						// access (FrameGraph.cpp) then ASSERTs the mismatch at
						// runtime.
						bool always_write = false;
						if (const Option* always = p.find_option("Always"))
						{
							// [Always = A | B]: write if ANY of the OR'd flags is
							// writeable, matching FrameGraph::ResourceFlags's own
							// bitwise-OR semantics.
							if (!always->value_atom.values.empty())
								always_write = std::any_of(always->value_atom.values.begin(), always->value_atom.values.end(),
									[](const HaveExpr& v) { return writeable_flag_names.count(v.expr) > 0; });
							else
								always_write = writeable_flag_names.count(always->value_atom.expr) > 0;
						}

						bool own_write = inside_view ? parent_is_write(p.name)
													  : (p.find_option("Write") != nullptr);
						bool write = always_write || own_write;
						out.emplace_back(p.name, write);
						if (p.find_option("Recreate"))
							out.emplace_back(p.name, true);
					}
				}
			};
			rec(pass->params, false, {});
		};

		global.AddGlobal("get_pass_accesses", jinja2::MakeCallable(
			[&, compute_pass_accesses](const std::string& pass_name) -> ValuesList
			{
				ValuesList result;
				Pass* pass = parsed.passes.find(pass_name);
				if (!pass) return result;

				std::vector<std::pair<std::string, bool>> acc;
				compute_pass_accesses(pass, acc);
				for (const auto& [id, write] : acc)
				{
					ValuesMap m;
					m["id"] = id;
					m["write"] = write;
					result.push_back(std::move(m));
				}
				return result;
			},
			ArgInfo{"pass_name"}
		));

		// FrameGraph::PassInfo of each pass, and the fields of every context they read. The FrameGraph reuses a pass's
		// last setup result while none of the fields it depends on changed, so these lists come from the parsed
		// conditions: a field missing from them would silently keep a stale graph.
		struct ContextUse
		{
			ValuesList passes, fields;
			std::string tables; // C++ names of the contexts
		};
		auto context_use_of = [&](const std::vector<const Pass*>& passes)
		{
			std::set<std::string> condition_owners, desc_owners;
			auto scan = [&](const HaveOptions& holder)
			{
				for (const auto& opt : holder.options)
				{
					auto& owners = condition_options.contains(opt.name) ? condition_owners : desc_owners;
					for (const auto& r : opt.value_atom.field_refs)
						owners.insert(r.owner);
					// [Size = ViewportContext::frame_size]
					if (opt.value_atom.field_refs.empty() && !opt.value_atom.owner_name.empty())
						desc_owners.insert(opt.value_atom.owner_name);
				}
			};
			for (const Pass* pass : passes)
			{
				scan(*pass);
				for (const auto& param : pass->params) scan(param);
			}

			ContextUse use;
			std::set<std::string> known;
			for (const auto& table : parsed.tables)
			{
				if (!condition_owners.contains(table.name) && !desc_owners.contains(table.name))
					continue;
				use.tables += "Table::" + table.qn + " ";
				for (const auto& v : table.values)
				{
					known.insert(table.name + "::" + v.name);
					use.fields.emplace_back(ValuesMap{
						{ "name", table.name + "::" + v.name },
						{ "table", table.qn },
						{ "field", v.name },
						{ "desc_only", !condition_owners.contains(table.name) },
					});
				}
			}

			for (const Pass* pass : passes)
			{
				bool complete = true;
				auto fields_of = [&](const HaveOptions& holder, std::set<std::string>& into)
				{
					for (const auto& o : holder.options)
					{
						if (unprovable_structural_options.contains(o.name)) complete = false;
						if (!condition_options.contains(o.name)) continue;
						if (!o.value_atom.deps_complete) complete = false;
						for (const auto& r : o.value_atom.field_refs)
						{
							const std::string name = r.owner + "::" + r.field;
							if (known.contains(name)) into.insert(name);
							else complete = false;
						}
					}
				};
				auto quoted = [](const std::set<std::string>& names)
				{
					std::string s;
					for (const auto& n : names) s += (s.empty() ? "\"" : ", \"") + n + "\"";
					return s;
				};
				std::set<std::string> condition, optional;
				fields_of(*pass, condition);
				for (const auto& param : pass->params) fields_of(param, optional);
				use.passes.emplace_back(ValuesMap{
					{ "name", pass->name },
					{ "condition_fields", quoted(condition) },
					{ "optional_fields", quoted(optional) },
					{ "complete", complete },
				});
			}
			return use;
		};

		// [Always = A] or [Always = A | B] on a leaf PassNode field, expanded
		// into a ready-to-interpolate "FrameGraph::ResourceFlags::A |
		// FrameGraph::ResourceFlags::B" expression for need_always()/
		// create_always() codegen. Resolved in C++ rather than jinja since
		// joining a variable-length reflected list with a per-item prefix
		// isn't something to rely on the jinja2cpp dialect supporting.
		global.AddGlobal("resolve_flags_expr", jinja2::MakeCallable(
			[&](const std::string& pass_name, const std::string& field_name) -> std::string
			{
				Pass* pass = parsed.passes.find(pass_name);
				if (!pass) return "";

				for (const auto& p : pass->params)
				{
					if (p.name != field_name) continue;

					const Option* always = p.find_option("Always");
					if (!always) return "";

					// [SkipEnablement]: an access flag rather than a usage, so it is
					// appended to whatever [Always] declared instead of replacing it.
					// See ResourceFlags::SkipEnablement.
					const std::string tail = p.find_option("SkipEnablement")
						? " | FrameGraph::ResourceFlags::SkipEnablement" : "";

					if (always->value_atom.values.empty())
						return "FrameGraph::ResourceFlags::" + always->value_atom.expr + tail;

					std::string result;
					bool first = true;
					for (const auto& v : always->value_atom.values)
					{
						if (!first) result += " | ";
						result += "FrameGraph::ResourceFlags::" + v.expr;
						first = false;
					}
					return result + tail;
				}
				return "";
			},
			ArgInfo{"pass_name"}, ArgInfo{"field_name"}
		));

		// [RecreateFlags = X] or [RecreateFlags = A | B]: the flags for the
		// builder.recreate() call on a [Recreate=X] field's new chain link,
		// resolved the same way [Always] is for resolve_flags_expr -- kept as
		// a separate option because [Always] is already spoken for by the
		// need() on the field's original chain link (recreate() always needs
		// a different flags value than the read it replaces).
		global.AddGlobal("resolve_recreate_flags_expr", jinja2::MakeCallable(
			[&](const std::string& pass_name, const std::string& field_name) -> std::string
			{
				Pass* pass = parsed.passes.find(pass_name);
				if (!pass) return "";

				for (const auto& p : pass->params)
				{
					if (p.name != field_name) continue;

					const Option* recreate_flags = p.find_option("RecreateFlags");
					if (!recreate_flags) return "";

					if (recreate_flags->value_atom.values.empty())
						return "FrameGraph::ResourceFlags::" + recreate_flags->value_atom.expr;

					std::string result;
					bool first = true;
					for (const auto& v : recreate_flags->value_atom.values)
					{
						if (!first) result += " | ";
						result += "FrameGraph::ResourceFlags::" + v.expr;
						first = false;
					}
					return result;
				}
				return "";
			},
			ArgInfo{"pass_name"}, ArgInfo{"field_name"}
		));

		// For a PassNode field whose type is a View (e.g. `GBuffer gbuffer;`),
		// resolves every leaf the View's OWN declaration marks [Always=X] into
		// a {name, flags} pair -- EXCEPT leaves this specific pass usage's own
		// [Write] / [Write={leaves...}] already covers (a leaf being written
		// elsewhere in this same setup() shouldn't also get a blanket Read
		// need()). Lets a consumer just declare `GBuffer gbuffer;` (or a
		// producer declare `[Write={...}] GBuffer gbuffer;`) and get the
		// equivalent of a hand-written bulk need() call for every common leaf
		// for free -- same one-source-of-truth reasoning as everything else
		// [Always] already covers, just recursed one level into a view group.
		global.AddGlobal("get_view_needs", jinja2::MakeCallable(
			[&](const std::string& pass_name, const std::string& field_name) -> ValuesList
			{
				ValuesList result;
				Pass* pass = parsed.passes.find(pass_name);
				if (!pass) return result;

				for (const auto& p : pass->params)
				{
					if (p.name != field_name) continue;

					View* view = parsed.views.find(p.class_no_template);
					if (!view) return result;

					std::set<std::string> write_set;
					bool write_all = false;
					if (const Option* w = p.find_option("Write"))
					{
						if (!w->value_atom.values.empty())
							for (const auto& v : w->value_atom.values) write_set.insert(v.expr);
						else if (!w->value_atom.expr.empty())
							write_set.insert(w->value_atom.expr);
						else
							write_all = true;
					}

					for (const auto& leaf : view->params)
					{
						if (write_all || write_set.count(leaf.name)) continue;

						const Option* always = leaf.find_option("Always");
						if (!always) continue;

						std::string flags;
						if (always->value_atom.values.empty())
							flags = "FrameGraph::ResourceFlags::" + always->value_atom.expr;
						else
						{
							bool first = true;
							for (const auto& v : always->value_atom.values)
							{
								if (!first) flags += " | ";
								flags += "FrameGraph::ResourceFlags::" + v.expr;
								first = false;
							}
						}

						ValuesMap m;
						m["name"] = leaf.name;
						m["flags"] = flags;
						result.push_back(std::move(m));
					}
					break;
				}
				return result;
			},
			ArgInfo{"pass_name"}, ArgInfo{"field_name"}
		));

		// [Size = 128] (a literal) resolves to "128" as-is. [Size =
		// ViewportContext::frame_size] (owner_name set, not a literal)
		// resolves to a get_context<Table::Owner>().field call -- the exact
		// call ContextTypeFor's static-upcast redirect (Core:Holdable) makes
		// correct regardless of which real C++ type actually implements
		// Table::Owner. A bare identifier with no owner (no known use yet)
		// passes through as-is, on the assumption it names something
		// visible in scope (e.g. a compile-time constant).
		global.AddGlobal("resolve_size_expr", jinja2::MakeCallable(
			[&](const std::string& pass_name, const std::string& field_name) -> std::string
			{
				Pass* pass = parsed.passes.find(pass_name);
				if (!pass) return "";

				for (const auto& p : pass->params)
				{
					if (p.name != field_name) continue;

					const Option* size = p.find_option("Size");
					if (!size) return "";

					// Raw (backtick) text is pasted verbatim -- the .prism author
					// already wrote a complete, valid C++ expression, so no
					// literal/owner-reference resolution applies to it.
					if (size->value_atom.is_raw)
						return size->value_atom.expr;

					if (size->value_atom.is_literal || size->value_atom.owner_name.empty())
						return size->value_atom.expr;

					return "builder.graph->get_context<" + qualify_cpp_type(size->value_atom.owner_name) + ">()." + size->value_atom.expr;
				}
				return "";
			},
			ArgInfo{"pass_name"}, ArgInfo{"field_name"}
		));

		global.AddGlobal("size_is_scalar", jinja2::MakeCallable(
			[&](const std::string& pass_name, const std::string& field_name) -> bool
			{
				if (Pass* pass = parsed.passes.find(pass_name))
					for (const auto& p : pass->params)
						if (p.name == field_name)
							if (const Option* size = p.find_option("Size"))
								return size_is_scalar(parsed, size->value_atom);
				return false;
			},
			ArgInfo{"pass_name"}, ArgInfo{"field_name"}
		));

		global.AddGlobal("get_pipeline_resources", jinja2::MakeCallable(
			[&](const std::string& pipeline_name) -> ValuesList
			{
				Pipeline* pipeline_ptr = parsed.pipelines.find(pipeline_name);
				if (!pipeline_ptr) return {};

				std::set<std::string> seen;
				ValuesList result;

				std::function<void(const std::list<ViewParam>&)> collect;
				collect = [&](const std::list<ViewParam>& params)
				{
					for (const auto& p : params)
					{
						View* view = parsed.views.find(p.class_no_template);
						if (view)
						{
							collect(view->params);
						}
						else
						{
							if (seen.insert(p.name).second)
								result.emplace_back(p.name);

							const Option* recreate = p.find_option("Recreate");
							if (recreate)
							{
								if (seen.insert(recreate->value_atom.expr).second)
									result.emplace_back(recreate->value_atom.expr);
							}
						}
					}
				};

				for (const auto& entry : pipeline_ptr->entries)
				{
					Pass* pass = parsed.passes.find(entry.name);
					if (pass)
						collect(pass->params);
				}

				return result;
			},
			ArgInfo{"pipeline_name"}
		));

		// Precomputes each pipeline's per-resource RW-state timeline (mirroring the
		// runtime add_pass grouping). Returns:
		//   { "resources": [ {id, states:[{write,begin,count}]}... ],
		//     "passes":    [ {pass, index}... ] }         // referenced by begin/count
		// where each pass ref is a PassID name + [Multiple] instance index.
		global.AddGlobal("get_pipeline_states", jinja2::MakeCallable(
			[&, compute_pass_accesses](const std::string& pipeline_name) -> ValuesMap
			{
				ValuesMap out;
				out["resources"] = ValuesList{};

				Pipeline* pipeline_ptr = parsed.pipelines.find(pipeline_name);
				if (!pipeline_ptr) return out;

				// A single pass touch: which pass (name + Multiple instance) and
				// whether it writes.
				struct Touch { std::string pass; uint32_t index; bool write; };

				// Per resource version (id + chain_index), ordered touches. A
				// recreate() starts a new chain version: within one pass instance,
				// the 2nd+ access to the same id is the recreate, and it plus every
				// later touch go to the new version. Separate first-seen order
				// keeps output deterministic.
				using Key = std::pair<std::string, uint32_t>;   // (id, chain_index)
				std::map<Key, std::vector<Touch>> touches;
				std::vector<Key>                  resource_order;
				std::map<std::string, uint32_t>   version;       // current chain version per id

				for (const auto& entry : pipeline_ptr->entries)
				{
					Pass* pass = parsed.passes.find(entry.name);
					if (!pass) continue;

					uint32_t count = 1;
					if (const Option* m = pass->find_option("Multiple"))
						count = (uint32_t)std::max(1, atoi(m->value_atom.expr.c_str()));

					std::vector<std::pair<std::string, bool>> accesses;
					compute_pass_accesses(pass, accesses);

					for (uint32_t inst = 0; inst < count; ++inst)
					{
						std::set<std::string> seen_in_pass;
						for (const auto& [id, write] : accesses)
						{
							if (!seen_in_pass.insert(id).second)
								++version[id];              // recreate -> next chain version

							Key key{ id, version[id] };
							auto it = touches.find(key);
							if (it == touches.end())
							{
								resource_order.push_back(key);
								it = touches.emplace(key, std::vector<Touch>{}).first;
							}
							it->second.push_back({ entry.name, inst, write });
						}
					}
				}

				// Group touches into states (new state on write, first touch, or
				// read-after-write). Each resource version owns its own states and
				// pass refs; state begin/count are offsets into that version's refs.
				ValuesList resources;
				for (const auto& key : resource_order)
				{
					const auto& id = key.first;
					const auto& ts = touches[key];

					ValuesList states;
					ValuesList pass_refs;
					bool have_state = false;
					bool cur_write = false;
					uint32_t begin = 0;
					uint32_t cnt = 0;

					auto flush = [&]()
					{
						if (!have_state) return;
						ValuesMap s;
						s["write"] = cur_write;
						s["begin"] = (int64_t)begin;
						s["count"] = (int64_t)cnt;
						states.push_back(std::move(s));
					};

					for (const auto& t : ts)
					{
						bool need_new = !have_state || t.write || cur_write;
						if (need_new)
						{
							flush();
							have_state = true;
							cur_write = t.write;
							begin = (uint32_t)pass_refs.size();
							cnt = 0;
						}
						ValuesMap pr;
						pr["pass"] = t.pass;
						pr["index"] = (int64_t)t.index;
						pass_refs.push_back(std::move(pr));
						++cnt;
					}
					flush();

					ValuesMap r;
					r["pass_refs"] = std::move(pass_refs);
					r["id"] = id;
					r["chain_index"] = (int64_t)key.second;
					r["states"] = std::move(states);
					resources.push_back(std::move(r));
				}

				out["resources"] = std::move(resources);
				return out;
			},
			ArgInfo{"pipeline_name"}
		));

		// Precomputes each pipeline's pass instances with queue type and prev-pass
		// dependency edges (the codegen equivalent of resolve_dependencies, run
		// over the same per-resource state timelines). Returns a list of
		//   { pass, index, compute, prev:[{pass,index}...] }
		// in pipeline order.
		global.AddGlobal("get_pipeline_passes", jinja2::MakeCallable(
			[&, compute_pass_accesses](const std::string& pipeline_name) -> ValuesList
			{
				ValuesList result;
				Pipeline* pipeline_ptr = parsed.pipelines.find(pipeline_name);
				if (!pipeline_ptr) return result;

				using Ref = std::pair<std::string, uint32_t>;   // (pass name, instance)
				struct Touch { Ref ref; bool write; };

				std::vector<std::pair<Ref, bool>>       order;    // (ref, compute) in pipeline order
				std::map<std::string, std::vector<Touch>> touches; // per resource, ordered
				std::vector<std::string>                resource_order;

				for (const auto& entry : pipeline_ptr->entries)
				{
					Pass* pass = parsed.passes.find(entry.name);
					if (!pass) continue;

					uint32_t count = 1;
					if (const Option* m = pass->find_option("Multiple"))
						count = (uint32_t)std::max(1, atoi(m->value_atom.expr.c_str()));
					// [Compute] on the PassNode says the pass CAN run on the compute
					// queue; [Async] on this pipeline entry says it SHOULD. Async is
					// opt-in: a compute pass with no [Async] runs inline on the direct
					// queue, which costs nothing extra and avoids a fence pair for work
					// that has nothing to overlap with.
					bool compute = pass->find_option("Compute") != nullptr
								&& (entry.find_option("Async") != nullptr
								 || entry.find_option("Async2") != nullptr
								 || entry.find_option("Async3") != nullptr);

					std::vector<std::pair<std::string, bool>> accesses;
					compute_pass_accesses(pass, accesses);

					for (uint32_t inst = 0; inst < count; ++inst)
					{
						Ref ref{ entry.name, inst };
						order.emplace_back(ref, compute);
						for (const auto& [id, write] : accesses)
						{
							auto it = touches.find(id);
							if (it == touches.end())
							{
								resource_order.push_back(id);
								it = touches.emplace(id, std::vector<Touch>{}).first;
							}
							it->second.push_back({ ref, write });
						}
					}
				}

				// prev-pass edges: for each resource, walk its states accumulating
				// 'related' (passes of prior states); each pass in the current
				// state depends on all of related. Aggregate across resources.
				std::map<Ref, std::set<Ref>> deps;
				for (const auto& id : resource_order)
				{
					const auto& ts = touches[id];
					std::set<Ref>         related;
					std::vector<Ref>      cur;      // current state's passes
					bool have = false, cur_write = false;

					auto flush = [&]() { for (const auto& r : cur) related.insert(r); cur.clear(); };

					for (const auto& t : ts)
					{
						bool need_new = !have || t.write || cur_write;
						if (need_new) { flush(); have = true; cur_write = t.write; }
						for (const auto& r : related)
							if (r != t.ref) deps[t.ref].insert(r);
						cur.push_back(t.ref);
					}
				}

				for (const auto& [ref, compute] : order)
				{
					ValuesMap m;
					m["pass"] = ref.first;
					m["index"] = (int64_t)ref.second;
					m["compute"] = compute;

					ValuesList prev;
					auto it = deps.find(ref);
					if (it != deps.end())
						for (const auto& r : it->second)   // std::set -> deterministic order
						{
							ValuesMap pr;
							pr["pass"] = r.first;
							pr["index"] = (int64_t)r.second;
							prev.push_back(std::move(pr));
						}
					m["prev"] = std::move(prev);
					result.push_back(std::move(m));
				}
				return result;
			},
			ArgInfo{"pipeline_name"}
		));

		global.GetSettings().extensions.Do = true;

		TemplatesLibrary cpp_templates("cpp");
		TemplatesLibrary hlsl_templates("hlsl");

		// The C++ of a namespace is written next to its .prism files (validate() keeps a namespace in one folder) as
		// module Generated.<namespace>:
		//   Generated.X.Common  enums, tables, constants, slots, render targets
		//   Generated.X.PSO     PSOs, in partitions if there are many
		//   Generated.X.<Name>  one per RaytracePSO, with its raygens and passes; apart from Common because those are
		//                       in the namespaces of the effects, which would then depend on this one and it on them
		//   Generated.X.Passes  the PassNodes; Generated.X.Pipelines the pipelines, which use passes of other namespaces
		//   Generated.X         re-exports those and the modules of the namespaces inside X
		// All but the last are what generated code imports, so X::Y can use what X declares.
		//
		// Each part of the solution (a folder of sources/) also has, in its own autogen folder:
		//   Generated.<Part>            re-exports the modules of its namespaces; its .cpp adds what the part declares to
		//                               the engine's lists of PSOs, slots, passes and resources
		//   Generated.<Part>.Resources  the ids of the resources its passes declare
		struct Section
		{
			std::string folder;
			std::string part;
			std::string enums, tables, constants, slots, rt;
			std::string passes, pass_bodies, pipelines, pipeline_bodies;
			const HaveName* first_const = nullptr;
			std::map<std::string, std::string> psos, rtx; // name -> definition; sorted, so the output does not depend on file order
		};
		std::map<std::string, Section> sections; // by namespace, "GI.DDGI"

		auto dotted_ns = [](const HaveName& d)
		{
			return d.ns.empty() ? std::string("Global") : d.dqn.substr(0, d.dqn.size() - d.name.size() - 1);
		};
		auto section_of = [&](const HaveName& d) -> Section&
		{
			Section& s = sections[dotted_ns(d)];
			s.folder = std::filesystem::absolute(d.loc.file).parent_path().lexically_normal().generic_string();
			s.part = part_of(d.loc);
			return s;
		};
		// The HAL's are part of module HAL, as partition HAL:Generated.X, because the HAL uses them itself.
		auto autogen_root = [&](const std::string& part) { return sources_path + "/" + part; };

		// Full C++ name -> the module that declares it.
		std::map<std::string, std::string> module_of;
		auto declare = [&](const HaveName& d, const std::string& cpp_name, const std::string& part)
		{
			module_of[cpp_name] = section_of(d).part == "HAL" ? "HAL" : "Generated." + dotted_ns(d) + "." + part;
		};
		for (auto& e : parsed.enums) declare(e, e.qn, "Common");
		for (auto& c : parsed.consts) declare(c, "Constants::" + c.qn, "Common");
		for (auto& t : parsed.tables)
		{
			if (t.find_option("RenderTarget")) declare(t, "RT::" + t.qn, "Common");
			if (t.find_option("shader_only")) continue;
			declare(t, "Table::" + t.qn, "Common");
			if (t.slot) declare(t, "Slots::" + t.qn, "Common");
		}

		for (auto& p : parsed.passes) declare(p, "Passes::" + p.qn, "Passes");
		for (auto& v : parsed.views) declare(v, "Passes::" + v.qn, "Passes");

		// The modules that declare what `text` names, besides the HAL.
		auto modules_in = [&](const std::string& text)
		{
			auto is_id = [&](size_t i) { return i < text.size() && (std::isalnum((unsigned char)text[i]) || text[i] == '_'); };
			std::set<std::string> found;
			for (size_t begin = 0; begin < text.size();)
			{
				if (!is_id(begin)) { ++begin; continue; }
				size_t end = begin;
				for (;;)
				{
					while (is_id(end)) ++end;
					// Each prefix: Table::UI::NinePatch::Compiled names Table::UI::NinePatch.
					if (auto it = module_of.find(text.substr(begin, end - begin)); it != module_of.end() && it->second != "HAL")
						found.insert(it->second);
					if (text.compare(end, 2, "::") != 0 || !is_id(end + 2)) break;
					end += 2;
				}
				begin = end;
			}
			return found;
		};
		std::map<std::string, std::string> part_of_module;
		for (const auto& [ns, s] : sections) part_of_module["Generated." + ns] = s.part;
		// Spectrum, Test and Tools are programs of their own and can't use each other; the engine's parts are below them.
		auto check_part_use = [&](const std::string& user, const std::string& part, const std::set<std::string>& used)
		{
			for (const auto& m : used)
			{
				const std::string& owner = part_of_module.at(m.substr(0, m.rfind('.')));
				if (owner != part && (owner != "RenderSystem" || part == "HAL"))
					throw std::runtime_error(user + " is in sources/" + part + " and uses " + m + " from sources/" + owner +
						"; a part can only use its own declarations and those of the engine below it (HAL, then RenderSystem)");
			}
		};

		std::map<std::string, std::set<std::string>> common_imports;
		auto write_module = [&](const std::string& part, const std::string& folder, const std::string& name, const std::vector<std::string>& exports,
			const std::string& body, bool frame_graph = false)
		{
			auto imports = modules_in(body);
			imports.erase(name);
			check_part_use(name, part, imports);
			if (name.ends_with(".Common")) common_imports[name] = imports;
			std::string file = name;
			std::replace(file.begin(), file.end(), ':', '.');
			const bool hal = part == "HAL";
			GeneratedFile(folder + "/autogen", file + ".ixx") << cpp_templates.generate(L"module", ValuesMap{
				{ "name", hal ? "HAL:" + name : name },
				{ "hal", hal },
				{ "frame_graph", frame_graph },
				{ "imports", ValuesList(imports.begin(), imports.end()) },
				{ "exports", ValuesList(exports.begin(), exports.end()) },
				{ "body", body },
			});
		};
		auto write_module_impl = [&](const std::string& part, const std::string& folder, const std::string& name, const std::string& body)
		{
			auto imports = modules_in(body);
			imports.erase(name);
			check_part_use(name, part, imports);
			GeneratedFile(folder + "/autogen", name + ".cpp") << cpp_templates.generate(L"module_impl", ValuesMap{
				{ "name", name },
				{ "imports", ValuesList(imports.begin(), imports.end()) },
				{ "body", body },
			});
		};

		for (auto& e : parsed.enums)
			section_of(e).enums += cpp_templates.generate2(L"enum", "enum", e) + "\n";

		for (auto& c : parsed.consts)
		{
			Section& s = section_of(c);
			if (!s.first_const) s.first_const = &c;
			s.constants += "\tconstexpr auto " + c.name + " = " + c.value_atom.expr + ";\n";
		}
		for (auto& [ns, s] : sections)
			if (s.first_const)
				s.constants = "export namespace Constants\n{\n\t" + s.first_const->ns_open + "\n" + s.constants + "\t" + s.first_const->ns_braces + "\n}\n";

		std::set<std::string> tables_done;
		// A table embeds the tables it uses by value, so those have to be defined above it.
		std::function<void(Table&)> add_table = [&](Table& table)
		{
			if (table.find_option("shader_only") || !tables_done.insert(table.name).second) return;
			for (const auto& used : table.used_tables)
				if (Table* t = parsed.find_table(used)) add_table(*t);
			section_of(table).tables += cpp_templates.generate2(L"table", "table", table) + "\n";
		};

		// Top-level namespace -> the PSOs of its PSOSet, which the engine builds together.
		struct PsoSet { std::set<std::string> items, d3d12_items; };
		std::map<std::string, std::map<std::string, PsoSet>> pso_sets; // by part
		auto add_pso = [&](const auto& pso, const std::string& name, std::string body)
		{
			section_of(pso).psos[name] = std::move(body);

			// [Template] PSOs are never built from their .prism default file and entry point: some caller always
			// fills in its own source (MaterialPreviewSession::rebuild_pso), so building one would be wasted.
			if (pso.find_option("Template"))
				return;
			const std::string ns = dotted_ns(pso);
			auto& set = pso_sets[section_of(pso).part][ns.substr(0, ns.find('.'))];
			(pso.find_option("ExcludeVulkan") ? set.d3d12_items : set.items).insert((pso.ns.empty() ? "" : pso.ns + "::") + name);
		};

		// Tables
		for (auto& table : parsed.tables)
		{
			if (table.find_option("nobind"))
				GeneratedFile(hlsl_path + "/tables", table.name + ".h") << hlsl_templates.generate2(
					L"nobind_table", "table", table);
			else
			{
				GeneratedFile(hlsl_path + "/tables", table.name + ".h") << hlsl_templates.generate2(
					L"table", "table", table);

				if (table.slot)
				{
					GeneratedFile(hlsl_path, table.name + ".h") << hlsl_templates.generate2(L"slot", "table", table);
				}
			}

			if (!table.find_option("shader_only"))
			{
				add_table(table);

				if (table.slot)
					section_of(table).slots += cpp_templates.generate2(L"slot", "table", table) + "\n";
			}

			if (table.find_option("RenderTarget"))
			{
				GeneratedFile(hlsl_path + "/rt", table.name + ".h") << hlsl_templates.generate2(L"rt", "rt", table);
				section_of(table).rt += cpp_templates.generate2(L"rt", "rt", table) + "\n";
			}
		}

		// PSO
		for (auto& pso : parsed.compute_pso)
			add_pso(pso, pso.name, cpp_templates.generate2(L"pso", "pso", pso));

		for (auto& pso : parsed.graphics_pso)
			add_pso(pso, pso.name, cpp_templates.generate2(L"pso", "pso", pso));

		for (auto& pso : parsed.workgraph_pso)
		{
			// No native SimpleWorkgraphPSO (.pso.ixx) generated any more --
			// this engine only ever runs the emulation path (per-node
			// ComputePSOs below); native D3D12 work graphs are being phased
			// out of the API and never built here. workgraph_nodes.jinja
			// still emits both branches of WG_* HLSL macros (toggled by the
			// WORKGRAPH_EMULATION compile define, see workgraph_node_pso.jinja),
			// since dev/workgraph_test.hlsl is shared source either way.
			GeneratedFile(hlsl_path + "/workgraph", pso.name + ".h") << hlsl_templates.generate2(L"workgraph_nodes", "pso", pso);

			for (auto& node : pso.nodes)
			{
				auto dp = make_map(pso);
				auto dn = make_map(node);
				ValuesMap params = {
					{"pso", Reflect(dp)},
					{"node", Reflect(dn)},
				};
				add_pso(pso, pso.name + "_" + node.name, cpp_templates.generate(L"workgraph_node_pso", params));
			}
		}

		// RTX. In file order, which is what assign_rtx_ids numbered them in.
		std::map<std::string, std::string> rtx_bodies;
		auto add_rtx = [&](auto& item, auto list, const wchar_t* cpp_template)
		{
			const std::string& name = item.find_option("Bind")->value_atom.expr;
			(parsed.find_rtx(name)->*list).emplace_back(item);
			rtx_bodies[name] += cpp_templates.generate2(cpp_template, "pso", item) + "\n";
		};
		for (auto& gen : parsed.raytrace_gen)
			add_rtx(gen, &RaytracePSO::gens, L"raygen_pass");
		for (auto& pass : parsed.raytrace_pass)
		{
			add_rtx(pass, &RaytracePSO::passes, L"raytrace_pass");
			GeneratedFile(hlsl_path + "/rtx", pass.name + ".h") << hlsl_templates.generate2(L"pass", "pso", pass);
		}
		for (auto& pso : parsed.raytrace_pso)
			section_of(pso).rtx[pso.name] = "export\n{\n" + rtx_bodies[pso.name] + cpp_templates.generate2(L"rtx_pso", "pso", pso) + "\n}\n";

		// Moves each `//@impl Class` ... `//@end` function out of the rendered header: the header keeps the
		// declaration and `bodies` gets the definition, qualified with Class.
		auto move_bodies = [](const std::string& text, std::string& bodies)
		{
			static constexpr std::string_view begin_mark = "//@impl ", end_mark = "//@end";
			std::string header;
			size_t pos = 0;
			for (size_t at; (at = text.find(begin_mark, pos)) != std::string::npos;)
			{
				const size_t class_end = text.find_first_of("\r\n", at);
				const size_t end = text.find(end_mark, at);
				const size_t open = text.find('{', class_end);
				if (end == std::string::npos || open > end) throw std::runtime_error("unterminated //@impl in a template");
				const std::string cls = text.substr(at + begin_mark.size(), class_end - at - begin_mark.size());

				auto trim = [](std::string s)
				{
					s.erase(0, s.find_first_not_of(" \t\r\n"));
					s.erase(s.find_last_not_of(" \t\r\n") + 1);
					return s;
				};
				std::string signature = trim(text.substr(class_end, open - class_end));
				header += text.substr(pos, at - pos) + signature + ";";

				if (signature.starts_with("static ")) signature.erase(0, 7);
				if (signature.ends_with(" override")) signature.resize(signature.size() - 9);
				signature.insert(signature.rfind(' ', signature.find('(')) + 1, cls + "::");
				bodies += signature + "\n" + trim(text.substr(open, end - open)) + "\n\n";
				pos = end + end_mark.size();
			}
			return header + text.substr(pos);
		};

		std::map<std::string, std::vector<const Pass*>> part_passes;
		for (auto& view : parsed.views)
			section_of(view).passes += cpp_templates.generate2(L"pass_view", "view", view) + "\n";
		for (auto& pass : parsed.passes)
		{
			Section& s = section_of(pass);
			part_passes[s.part].push_back(&pass);
			s.passes += move_bodies(cpp_templates.generate2(L"pass", "pass", pass), s.pass_bodies) + "\n";

			const bool condition = pass.find_option("RunAlways") || pass.find_option("SetupCondition") || pass.find_option("RenderCondition");
			if (condition || pass.find_option("Static") || pass.find_option("PreSetup"))
				s.passes += cpp_templates.generate2(L"pass_default", "pass", pass) + "\n";
			if (condition)
				s.pass_bodies += cpp_templates.generate2(L"pass_setup", "pass", pass);
		}
		for (auto& pipeline : parsed.pipelines)
		{
			Section& s = section_of(pipeline);
			s.pipelines += move_bodies(cpp_templates.generate2(L"pipeline", "pipeline", pipeline), s.pipeline_bodies) + "\n";
		}

		// PSOs carry real code (~0.08 s each to compile), so many are split to build in parallel.
		constexpr size_t max_pso_per_partition = 12;

		std::map<std::string, std::vector<std::string>> umbrella_exports;
		std::map<std::string, std::filesystem::path> umbrella_folders;
		std::map<std::string, std::string> umbrella_parts;
		std::map<std::string, std::vector<std::string>> part_exports;
		for (const auto& [ns, s] : sections)
		{
			const std::string name = "Generated." + ns;
			const std::string common = s.enums + s.tables + s.constants + s.slots + s.rt;

			if (s.part == "HAL")
			{
				if (!s.psos.empty() || !s.rtx.empty() || !s.passes.empty() || !s.pipelines.empty())
					throw std::runtime_error("namespace " + ns + " is in sources/HAL and has a PSO or a pass; only the layers above the HAL can have those");
				write_module(s.part, s.folder, name, {}, common);
				continue;
			}

			std::vector<std::string> own;
			if (!common.empty())
			{
				write_module(s.part, s.folder, name + ".Common", {}, common);
				own.push_back(name + ".Common");
			}
			if (!s.psos.empty())
			{
				const size_t parts = (s.psos.size() + max_pso_per_partition - 1) / max_pso_per_partition;
				std::vector<std::string> partitions;
				auto it = s.psos.begin();
				for (size_t part = 0; part < parts; ++part)
				{
					std::string body;
					for (size_t left = (s.psos.size() + parts - 1 - part) / parts; left; --left, ++it)
						body += it->second + "\n";
					partitions.push_back(":Part" + std::to_string(part + 1));
					write_module(s.part, s.folder, name + ".PSO" + (parts > 1 ? partitions.back() : ""), {}, body);
				}
				if (parts > 1)
					write_module(s.part, s.folder, name + ".PSO", partitions, "");
				own.push_back(name + ".PSO");
			}
			for (const auto& [rtx, body] : s.rtx)
			{
				write_module(s.part, s.folder, name + "." + rtx, {}, body);
				own.push_back(name + "." + rtx);
			}
			if (!s.passes.empty())
			{
				write_module(s.part, s.folder, name + ".Passes", {}, s.passes, true);
				write_module_impl(s.part, s.folder, name + ".Passes", s.pass_bodies);
				own.push_back(name + ".Passes");
			}
			if (!s.pipelines.empty())
			{
				write_module(s.part, s.folder, name + ".Pipelines", {}, s.pipelines, true);
				write_module_impl(s.part, s.folder, name + ".Pipelines", s.pipeline_bodies);
				own.push_back(name + ".Pipelines");
			}
			if (own.empty()) continue;

			auto& exports = umbrella_exports[ns];
			exports.insert(exports.end(), own.begin(), own.end());
			umbrella_folders[ns] = s.folder;

			// Its parents, up to the module of the part. One with no declarations of its own goes to the folder
			// that has all of its children.
			for (std::string child = ns; !child.empty();)
			{
				const size_t dot = child.rfind('.');
				const std::string parent = dot == std::string::npos ? "" : child.substr(0, dot);
				auto& list = parent.empty() ? part_exports[s.part] : umbrella_exports[parent];
				umbrella_parts[child] = s.part;
				if (std::find(list.begin(), list.end(), "Generated." + child) == list.end())
					list.push_back("Generated." + child);
				if (auto p = sections.find(parent); p != sections.end())
					umbrella_folders[parent] = p->second.folder;
				else if (!parent.empty())
				{
					std::filesystem::path both;
					const std::filesystem::path a = umbrella_folders[child];
					// Denoise.NRD is in Denoise/NRD, but Quanta.Dev is in Quanta.
					const auto [at, first] = umbrella_folders.emplace(parent, a.filename() == child.substr(dot + 1) ? a.parent_path() : a);
					if (!first)
					{
						for (auto x = a.begin(), y = at->second.begin(); x != a.end() && y != at->second.end() && *x == *y; ++x, ++y)
							both /= *x;
						at->second = both;
					}
				}
				child = parent;
			}
		}

		// Two namespaces that use each other's types can't be compiled as modules.
		std::set<std::string> checked;
		std::vector<std::string> path;
		std::function<void(const std::string&)> check_cycle = [&](const std::string& name)
		{
			if (auto at = std::find(path.begin(), path.end(), name); at != path.end())
			{
				std::string text;
				for (; at != path.end(); ++at) text += *at + " -> ";
				throw std::runtime_error("these namespaces use each other's types: " + text + name);
			}
			if (!checked.insert(name).second) return;
			path.push_back(name);
			for (const auto& used : common_imports[name]) check_cycle(used);
			path.pop_back();
		};
		for (const auto& [ns, s] : sections) check_cycle("Generated." + ns + ".Common");

		for (const auto& [ns, exports] : umbrella_exports)
			write_module(umbrella_parts.at(ns), umbrella_folders[ns].generic_string(), "Generated." + ns, exports, "");

		std::set<std::string> parts;
		for (const auto& [ns, s] : sections) parts.insert(s.part);
		const auto engine_resources = resources_of(part_passes["RenderSystem"]);
		for (const auto& part : parts)
		{
			const bool hal = part == "HAL";
			const std::string name = "Generated." + part;
			const std::string folder = autogen_root(part);
			const auto& passes = part_passes[part];
			const auto resources = resources_of(passes);

			// A program that has a resource of the engine's takes its id from there: a second declaration would be ambiguous.
			ValuesList own_resources;
			for (const auto& r : resources)
				if (part == "RenderSystem" || std::ranges::find(engine_resources, r) == engine_resources.end())
					own_resources.emplace_back(r);

			ValuesList slots;
			// Every table used as the element of a structured buffer, for the debug buffer viewer.
			std::set<std::string> element_tables;
			std::string element_names;
			for (auto& table : parsed.tables)
			{
				if (part_of(table.loc) != part) continue;
				if (table.slot)
					slots.emplace_back(ValuesMap{ { "name", table.name }, { "id", table.slot->id } });
				for (auto& v : table.values)
					if (v.class_no_template.find("StructuredBuffer") != std::string::npos)
						if (auto element = parsed.tables.find(v.template_arg); element && !element->find_option("shader_only"))
							if (element_tables.insert("Table::" + element->qn).second)
								element_names += "Table::" + element->qn + " ";
			}

			ValuesList pso_set_list;
			std::set<std::string> list_imports;
			for (const auto& [set_name, set] : pso_sets[part])
			{
				pso_set_list.emplace_back(ValuesMap{
					{ "name", set_name },
					{ "items", ValuesList(set.items.begin(), set.items.end()) },
					{ "d3d12_items", ValuesList(set.d3d12_items.begin(), set.d3d12_items.end()) },
				});
			}
			for (const auto& [ns, s] : sections)
				if (s.part == part && !s.psos.empty())
					list_imports.insert("Generated." + ns + ".PSO");

			auto context = context_use_of(passes);
			list_imports.merge(modules_in(context.tables));
			check_part_use(name, part, list_imports);

			auto element_imports = modules_in(element_names);
			check_part_use(name, part, element_imports);

			if (!hal)
			{
				auto exports = part_exports[part];
				if (!own_resources.empty())
				{
					write_module(part, folder, name + ".Resources", {}, cpp_templates.generate(L"resources", ValuesMap{ { "resources", own_resources } }), true);
					exports.push_back(name + ".Resources");
				}
				write_module(part, folder, name, exports, cpp_templates.generate(L"pso_sets", ValuesMap{ { "pso_sets", pso_set_list } }));
			}
			const std::string module = hal ? "HAL" : name;
			GeneratedFile(folder + "/autogen", name + ".cpp") << cpp_templates.generate(L"part", ValuesMap{
				{ "module", module },
				{ "part", part },
				{ "hal", hal },
				{ "imports", ValuesList(list_imports.begin(), list_imports.end()) },
				{ "slots", slots },
				{ "resources", ValuesList(resources.begin(), resources.end()) },
				{ "fields", context.fields },
				{ "passes", context.passes },
				{ "pso_sets", pso_set_list },
			});
			GeneratedFile(folder + "/autogen", name + ".BufferElements.cpp") << cpp_templates.generate(L"buffer_elements", ValuesMap{
				{ "module", module },
				{ "part", part },
				{ "hal", hal },
				{ "imports", ValuesList(element_imports.begin(), element_imports.end()) },
				{ "types", ValuesList(element_tables.begin(), element_tables.end()) },
			});
		}

		// Lives at the shader root (next to sig_hlsl.hlsl), not under autogen/,
		// and is included by bare filename everywhere -- see the comment on
		// those #include lines for why.
		GeneratedFile(shaders_path, "enums.h") << hlsl_templates.generate(L"enums");

		std::vector<std::string> generated_folders = { hlsl_path };
		for (const auto& entry : std::filesystem::recursive_directory_iterator(sources_path))
			if (entry.is_directory() && entry.path().filename() == "autogen")
				generated_folders.push_back(entry.path().generic_string());

		// shaders_path itself is not swept: it holds hand-written shaders, and
		// its one generated file (enums.h) is always written.
		for (auto& f : remove_stale_outputs(generated_folders))
			std::cout << "removed stale " << f << std::endl;
	}
	catch (std::exception& e)
	{
		std::cout << "Error: " << e.what() << std::endl;
		result = 1;
	}

	return result;
}
