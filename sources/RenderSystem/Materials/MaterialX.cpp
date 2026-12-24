module;
// MaterialX's headers are mutually dependent (Element.h / Interface.h /
// Definition.h include each other) and don't survive being imported as
// header units, so they're included textually here instead of through a
// wrapper module.
#include <MaterialXCore/Document.h>
#include <MaterialXCore/Definition.h>
#include <MaterialXFormat/File.h>
#include <MaterialXFormat/Util.h>
#include <MaterialXFormat/XmlIo.h>

module Graphics:Materials.MaterialX;

import Core;
import GUI;
import :TextureAsset;
import :Materials.UniversalMaterial;

SERIALIZE_IMPL(MaterialXNode)
{
    SAVE_PARENT(MaterialNode);
    ar& NVP(nodedef);
    ar& NVP(uniforms);
    IF_LOAD() ensure_uniforms();
}

REGISTER_TYPE(MaterialXNode);
CEREAL_REGISTER_POLYMORPHIC_RELATION(MaterialNode, MaterialXNode);
CEREAL_FORCE_REGISTER(MaterialXNode);
CEREAL_FORCE_REGISTER_RELATION(MaterialNode, MaterialXNode);

namespace
{
    bool map_type(const std::string& mx_type, ShaderParamType& out)
    {
        auto& p = ShaderParams::get();

        if (mx_type == "float")                         out = p.FLOAT1;
        else if (mx_type == "integer")                  out = p.INT;
        else if (mx_type == "boolean")                  out = p.BOOL;
        else if (mx_type == "vector2")                  out = p.FLOAT2;
        else if (mx_type == "vector3" || mx_type == "color3") out = p.FLOAT3;
        else if (mx_type == "vector4" || mx_type == "color4") out = p.FLOAT4;
        else return false;

        return true;
    }

    // "0.5, 0.5, 0.5" -> {0.5, 0.5, 0.5}; anything unparsable is skipped.
    std::vector<float> parse_floats(const std::string& s)
    {
        std::vector<float> res;
        std::stringstream ss(s);
        std::string item;

        while (std::getline(ss, item, ','))
        {
            try { res.push_back(std::stof(item)); }
            catch (const std::exception&)
            {
                // MaterialX booleans.
                if (item.find("true") != std::string::npos)
                    res.push_back(1.0f);
                else if (item.find("false") != std::string::npos)
                    res.push_back(0.0f);
            }
        }

        return res;
    }

    // MaterialX geometry properties the graph can supply: its own texcoord and
    // position inputs. Normals/tangents/bitangents have no graph input yet, so
    // those stay at the zero default.
    bool is_uv_prop(const std::string& p) { return p == "UV0"; }
    bool is_position_prop(const std::string& p) { return p == "Pobject" || p == "Pworld"; }

    bool is_geometry_category(const std::string& c) { return c == "normal" || c == "tangent" || c == "bitangent"; }

    // Texture sampling isn't a plain function call (the texture is a bindless
    // index and the shader supplies the sampler and lod), so these two nodes
    // emit their own code in MaterialXNode::operator(). Their `file` input is
    // a TEXTURE port fed by a TextureAssetNode, like SamplingNode's.
    bool is_image_category(const std::string& c) { return c == "image" || c == "tiledimage" || c == "triplanarprojection"; }

    // Shading-frame global (mx_stdlib.hlsl) behind a defaultgeomprop: all of
    // N/T/B in any space resolve to the world-space frame. Anything else
    // (Pview, ...) has no source yet and stays zero.
    std::string geometry_global(const std::string& prop)
    {
        if (prop == "Nworld" || prop == "Nobject")
            return "mx_geom_normal";

        if (prop == "Tworld" || prop == "Tobject")
            return "mx_geom_tangent";

        if (prop == "Bworld" || prop == "Bobject")
            return "mx_geom_bitangent";

        return "float3(0.0, 0.0, 0.0)";
    }

    std::string trim(const std::string& s)
    {
        auto b = s.find_first_not_of(" \t");
        auto e = s.find_last_not_of(" \t");
        return b == std::string::npos ? std::string() : s.substr(b, e - b + 1);
    }

    // "1" stays valid inside float3(1, 0, 0), but a bare scalar default of
    // "1" would be an int literal -- spell floats as floats.
    std::string float_literal(const std::string& s)
    {
        auto t = trim(s);

        if (t.empty())
            return "0.0";

        if (t.find_first_of(".eE") == std::string::npos && t.find_first_of("nN") == std::string::npos)
            t += ".0";

        return t;
    }

    // HLSL literal for a MaterialX default value string ("0.5, 0.5, 0.5").
    // An absent value becomes zero of that type.
    std::string default_literal(const ShaderParamType& type, const std::string& value)
    {
        if (type.M == 3)  // INT
            return trim(value).empty() ? "0" : trim(value);

        if (type.M == 4)  // BOOL
            return trim(value) == "true" ? "true" : "false";

        if (type.N == 1)
            return float_literal(value);

        std::vector<std::string> comps;
        std::stringstream ss(value);
        std::string item;

        while (std::getline(ss, item, ','))
            comps.push_back(float_literal(item));

        // Missing or short values pad with zero rather than emit a call
        // with the wrong component count.
        while ((int)comps.size() < type.N)
            comps.push_back("0.0");

        std::string res = type.name + "(";

        for (int i = 0; i < type.N; i++)
            res += (i ? ", " : "") + comps[i];

        return res + ")";
    }

    // Names of every mx_* identifier that appears followed by '(' in the
    // stdlib source: the set of HLSL functions a nodedef can resolve to.
    std::set<std::string> scan_functions(const std::string& source)
    {
        std::set<std::string> res;

        for (size_t pos = source.find("mx_"); pos != std::string::npos; pos = source.find("mx_", pos + 1))
        {
            if (pos > 0 && (std::isalnum((unsigned char)source[pos - 1]) || source[pos - 1] == '_'))
                continue;

            size_t end = pos;

            while (end < source.size() && (std::isalnum((unsigned char)source[end]) || source[end] == '_'))
                end++;

            size_t next = end;

            while (next < source.size() && (source[next] == ' ' || source[next] == '\t'))
                next++;

            if (next < source.size() && source[next] == '(')
                res.insert(source.substr(pos, end - pos));
        }

        return res;
    }
}

size_t MaterialXLibrary::register_nodes(const std::filesystem::path& root, const std::filesystem::path& hlsl_stdlib)
{
    defs.clear();
    index.clear();

    std::string hlsl;
    {
        std::ifstream file(hlsl_stdlib, std::ios::binary);

        if (!file)
        {
            Log::get() << Log::level_error << "MaterialX: cannot read " << hlsl_stdlib.string() << Log::endl;
            return 0;
        }

        std::stringstream ss;
        ss << file.rdbuf();
        hlsl = ss.str();

        // Implementations spill into generated files pulled in with #include
        // "name" (relative to the stdlib file), which count as implemented too.
        for (size_t pos = hlsl.find("#include \""); pos != std::string::npos; pos = hlsl.find("#include \"", pos + 1))
        {
            size_t begin = pos + 10;
            size_t end = hlsl.find('"', begin);

            if (end == std::string::npos)
                break;

            std::ifstream included(hlsl_stdlib.parent_path() / hlsl.substr(begin, end - begin), std::ios::binary);

            if (!included)
                continue;

            std::stringstream inc;
            inc << included.rdbuf();
            hlsl += "\n" + inc.str();
        }
    }

    auto implemented = scan_functions(hlsl);
    library_root = root;

    try
    {
        auto doc = MaterialX::createDocument();
        MaterialX::loadLibraries({ MaterialX::FilePath("libraries/stdlib") }, MaterialX::FileSearchPath(root.string()), doc);

        for (auto& nd : doc->getNodeDefs())
        {
            std::string function = "mx_" + nd->getNodeString();
            const std::string name = nd->getName();

            if (name.size() > 2 && name.compare(name.size() - 2, 2, "FA") == 0)
                function += "_fa";

            // A nodedef family whose members differ only in output type
            // (worleynoise2d float/vector2/vector3) can't share one HLSL
            // overload set, so it may name its variants mx_<category>_<type>.
            const bool is_image = is_image_category(nd->getNodeString());

            if (is_image)
                function = "mx_image";
            else if (!implemented.count(function))
            {
                auto outputs = nd->getActiveOutputs();

                if (outputs.empty())
                    continue;

                function += "_" + outputs[0]->getType();
            }

            if (!is_image && !implemented.count(function))
                continue;

            MxNodeDef def;
            def.name = name;
            def.category = nd->getNodeString();
            def.group = nd->getNodeGroup();
            def.function = function;

            bool supported = true;

            for (auto& in : nd->getActiveInputs())
            {
                MxPortDef port;
                port.name = in->getName();
                port.mx_type = in->getType();

                // The geometry nodes' `space` (model/object/world) is a string,
                // which the graph can't carry. They always answer in world
                // space, so the input is simply not exposed.
                if (port.mx_type == "string" && is_geometry_category(def.category))
                    continue;

                if (is_image)
                {
                    // Address modes, layers and frame ranges are strings the
                    // graph can't carry; the engine's sampler decides wrapping.
                    if (port.mx_type == "string" || port.name == "frameoffset")
                        continue;

                    if (port.mx_type == "filename")
                    {
                        port.type = ShaderParams::get().TEXTURE;
                        def.inputs.push_back(port);
                        continue;
                    }
                }

                supported &= map_type(port.mx_type, port.type);
                port.default_hlsl = supported ? default_literal(port.type, in->getValueString()) : "";
                port.geomprop = in->getAttribute("defaultgeomprop");

                // Frame vectors come from the shader's shading-frame globals
                // (mx_set_geometry); an unconnected input reads them directly.
                if (!port.geomprop.empty() && !is_uv_prop(port.geomprop) && !is_position_prop(port.geomprop))
                    port.default_hlsl = geometry_global(port.geomprop);

                // int and bool inputs are editable constants too, held as floats.
                if (supported && (port.type.M == 3 || port.type.M == 4))
                {
                    std::string text = in->getValueString();
                    port.default_values = { text == "true" ? 1.0f : text == "false" ? 0.0f : (parse_floats(text).empty() ? 0.0f : parse_floats(text)[0]) };

                    if (port.type.M == 3)
                    {
                        auto hi = parse_floats(in->getAttribute("uisoftmax"));
                        port.soft_min = 0.0f;
                        port.soft_max = hi.empty() ? std::max(8.0f, port.default_values[0] * 2) : hi[0];

                        // enum="Distance,Solid" enumvalues="0,1"
                        std::stringstream names(in->getAttribute("enum"));
                        std::string item;

                        while (std::getline(names, item, ','))
                            port.enum_names.push_back(trim(item));

                        port.enum_values = parse_floats(in->getAttribute("enumvalues"));

                        if (port.enum_values.size() != port.enum_names.size())
                        {
                            port.enum_values.clear();

                            for (size_t e = 0; e < port.enum_names.size(); e++)
                                port.enum_values.push_back((float)e);
                        }
                    }
                }

                if (supported && port.type.M == 1)
                {
                    port.default_values = parse_floats(in->getValueString());
                    port.default_values.resize(port.type.N, 0.0f);

                    // Slider range: MaterialX's own soft limits when given,
                    // otherwise [0,1] widened to cover the default.
                    auto lo = parse_floats(in->getAttribute("uisoftmin"));
                    auto hi = parse_floats(in->getAttribute("uisoftmax"));
                    float d = port.default_values[0];

                    port.soft_min = lo.empty() ? std::min(0.0f, d * 2) : lo[0];
                    port.soft_max = hi.empty() ? std::max(1.0f, d * 2) : hi[0];
                }

                def.inputs.push_back(port);
            }

            // A nodedef declares either explicit outputs (multi-output
            // nodes such as separate3) or just a `type`, meaning one
            // output named "out".
            auto outputs = nd->getActiveOutputs();

            if (outputs.empty())
            {
                MxPortDef port;
                port.name = "out";
                port.mx_type = nd->getType();
                supported &= map_type(port.mx_type, port.type);
                def.outputs.push_back(port);
            }
            else
                for (auto& out : outputs)
                {
                    MxPortDef port;
                    port.name = out->getName();
                    port.mx_type = out->getType();
                    supported &= map_type(port.mx_type, port.type);
                    def.outputs.push_back(port);
                }

            if (!supported || def.outputs.empty())
                continue;

            index[def.name] = defs.size();
            defs.push_back(std::move(def));
        }
    }
    catch (const std::exception& e)
    {
        Log::get() << Log::level_error << "MaterialX: failed to load standard library from "
            << root.string() << ": " << e.what() << Log::endl;
        defs.clear();
        index.clear();
        return 0;
    }

    // Registered in (group, name) order so each submenu reads alphabetically
    // regardless of the order nodedefs appear in the library file.
    std::vector<const MxNodeDef*> ordered;

    for (auto& def : defs)
        ordered.push_back(&def);

    std::sort(ordered.begin(), ordered.end(), [](const MxNodeDef* a, const MxNodeDef* b)
        {
            return std::tie(a->group, a->name) < std::tie(b->group, b->name);
        });

    for (auto* def_ptr : ordered)
    {
        auto& def = *def_ptr;
        std::string short_name = def.name.rfind("ND_", 0) == 0 ? def.name.substr(3) : def.name;
        auto copy = def;

        FlowGraph::FlowSystem::get().register_node("MaterialX/" + def.group + "/" + short_name, [copy]() -> FlowGraph::Window::ptr
            {
                return std::make_shared<MaterialXNode>(copy);
            });
    }

    Log::get() << Log::level_info << "MaterialX: registered " << defs.size() << " nodes" << Log::endl;
    return defs.size();
}

const MxNodeDef* MaterialXLibrary::find(const std::string& nodedef_name) const
{
    auto it = index.find(nodedef_name);
    return it == index.end() ? nullptr : &defs[it->second];
}

MaterialXNode::MaterialXNode(const MxNodeDef& def) : nodedef(def.name)
{
    // Title shown on the node: the nodedef name without MaterialX's ND_ prefix.
    name = def.name.rfind("ND_", 0) == 0 ? def.name.substr(3) : def.name;

    for (auto& in : def.inputs)
        register_input(in.name, in.type);

    for (auto& out : def.outputs)
        register_output(out.name, out.type);

    uniforms.assign(def.inputs.size(), nullptr);
    ensure_uniforms();
}

void MaterialXNode::ensure_uniforms()
{
    auto* def = MaterialXLibrary::get().find(nodedef);

    if (!def)
        return;

    uniforms.resize(def->inputs.size());

    for (size_t i = 0; i < def->inputs.size(); i++)
    {
        auto& in = def->inputs[i];

        if (uniforms[i] || in.type.M == 2 || !in.geomprop.empty())
            continue;

        auto u = std::make_shared<Uniform>();
        u->name = in.name;
        // int and bool are stored as float and cast where used.
        u->type = (in.type.M == 3 || in.type.M == 4) ? ShaderParams::get().FLOAT1 : in.type;

        for (int c = 0; c < u->type.N && c < (int)in.default_values.size(); c++)
            std::memcpy(&u->value.raw_data[c], &in.default_values[c], sizeof(float));

        uniforms[i] = u;
    }
}

void MaterialXNode::on_add(::FlowGraph::Graph* g)
{
    MaterialNode::on_add(g);

    auto* mat_graph = dynamic_cast<MaterialGraph*>(g);
    auto* def = MaterialXLibrary::get().find(nodedef);

    if (!mat_graph || !def)
        return;

    // A real, visible wire rather than a hidden default: the graph's
    // texcoord/position values only exist as that function's own parameters,
    // so there is nothing to name from inside this node.
    for (size_t i = 0; i < def->inputs.size() && i < input_parametres.size(); i++)
    {
        if (input_parametres[i]->has_input())
            continue;

        if (is_uv_prop(def->inputs[i].geomprop))
            mat_graph->get_texcoord()->link(input_parametres[i]);
        else if (is_position_prop(def->inputs[i].geomprop))
            mat_graph->get_position()->link(input_parametres[i]);
    }
}

GUI::base::ptr MaterialXNode::create_editor_window()
{
    auto* def = MaterialXLibrary::get().find(nodedef);
    auto panel = std::make_shared<GUI::Elements::layouts::vertical>();
    panel->docking     = GUI::dock::TOP;
    // The node body sizes itself from its children, so rows docked TOP have
    // no parent width to stretch to unless the panel fixes one.
    panel->width_size  = GUI::size_type::FIXED;
    panel->height_size = GUI::size_type::MATCH_CHILDREN;
    bool any_slider = false;

    // The color picker is wider than a slider row needs to be.
    bool any_color = false;

    for (size_t i = 0; def && i < def->inputs.size() && i < uniforms.size(); i++)
        any_color |= uniforms[i] && (def->inputs[i].mx_type == "color3" || def->inputs[i].mx_type == "color4");

    panel->size = { any_color ? 300.0f : 200.0f, 0 };

    for (size_t i = 0; def && i < def->inputs.size() && i < uniforms.size(); i++)
    {
        auto uniform = uniforms[i];

        if (!uniform)
            continue;

        auto& port = def->inputs[i];

        // Colors get the same picker the Vector node uses; alpha (color4) is
        // the picker's own alpha slider, and is ignored for color3.
        if (port.mx_type == "color3" || port.mx_type == "color4")
        {
            auto make_gap = []
            {
                auto gap = std::make_shared<GUI::base>();
                gap->docking     = GUI::dock::TOP;
                gap->height_size = GUI::size_type::FIXED;
                gap->size        = { 0, 8 };
                return gap;
            };

            panel->add_child(make_gap());

            auto title = std::make_shared<GUI::Elements::label>();
            title->text        = port.name;
            title->docking     = GUI::dock::TOP;
            title->height_size = GUI::size_type::FIXED;
            title->size        = { 0, 18 };
            title->magnet_text = FW1_LEFT | FW1_VCENTER | FW1_NOWORDWRAP;
            panel->add_child(title);

            float rgba[4] = { 0, 0, 0, 1 };

            for (int c = 0; c < port.type.N; c++)
                std::memcpy(&rgba[c], &uniform->value.raw_data[c], sizeof(float));

            const int components = port.type.N;
            auto picker = std::make_shared<GUI::Elements::color_picker>();
            picker->docking = GUI::dock::TOP;
            picker->set_channels(components == 3 ? GUI::Elements::color_channels::RGB : GUI::Elements::color_channels::RGBA);
            picker->set_color(float4(rgba[0], rgba[1], rgba[2], rgba[3]));
            picker->on_change.register_handler(nullptr, [uniform, components](float4 color)
            {
                float v[4] = { color.x, color.y, color.z, color.w };

                for (int c = 0; c < components; c++)
                    std::memcpy(&uniform->value.raw_data[c], &v[c], sizeof(float));

                uniform->on_change(uniform.get());
            });
            panel->add_child(picker);
            panel->add_child(make_gap());

            any_slider = true;
            continue;
        }

        // bool: a checkbox. int: a drop-down when MaterialX lists an enum,
        // otherwise a slider that snaps to whole numbers. Both edit the float
        // uniform the value is stored in.
        if (port.type.M == 4)
        {
            float current;
            std::memcpy(&current, &uniform->value.raw_data[0], sizeof(float));

            auto box = std::make_shared<GUI::Elements::check_box_text>();
            box->docking = GUI::dock::TOP;
            box->get_label()->text = port.name;
            box->get_check()->set_checked(current != 0.0f);
            box->on_check = [uniform](bool checked)
            {
                float v = checked ? 1.0f : 0.0f;
                std::memcpy(&uniform->value.raw_data[0], &v, sizeof(float));
                uniform->on_change(uniform.get());
            };

            panel->add_child(box);
            any_slider = true;
            continue;
        }

        if (port.type.M == 3 && !port.enum_names.empty())
        {
            float current;
            std::memcpy(&current, &uniform->value.raw_data[0], sizeof(float));

            auto row = std::make_shared<GUI::Elements::layouts::horizontal>();
            row->docking = GUI::dock::TOP;
            row->x_type  = GUI::pos_x_type::LEFT;

            auto label = std::make_shared<GUI::Elements::label>();
            label->text = port.name;
            row->add_child(label);

            auto combo = std::make_shared<GUI::Elements::combo_box>();

            for (size_t e = 0; e < port.enum_names.size(); e++)
            {
                auto item = combo->add_item(port.enum_names[e]);
                float value = port.enum_values[e];
                item->on_select = [uniform, value]()
                {
                    std::memcpy(&uniform->value.raw_data[0], &value, sizeof(float));
                    uniform->on_change(uniform.get());
                };

                if (value == current)
                    combo->get_label()->text = port.enum_names[e];
            }

            // combo_box does not size itself to its items.
            float widest = 0;
            for (auto& n : port.enum_names)
                widest = std::max(widest, Text::Engine::get().measure(n, { 16, Text::Weight::Light }).x);

            combo->size = { widest + 35.0f, combo->size->y };
            row->add_child(combo);

            panel->add_child(row);
            any_slider = true;
            continue;
        }

        for (int c = 0; c < port.type.N; c++)
        {
            float current;
            std::memcpy(&current, &uniform->value.raw_data[c], sizeof(float));

            auto row = std::make_shared<GUI::base>();
            row->docking     = GUI::dock::TOP;
            row->height_size = GUI::size_type::FIXED;
            row->size        = { 0, 22 };

            auto label = std::make_shared<GUI::Elements::label>();
            label->text        = port.type.N == 1 ? port.name : port.name + "." + "xyzw"[c];
            label->docking     = GUI::dock::LEFT;
            label->width_size  = GUI::size_type::FIXED;
            label->size        = { 70, 0 };
            label->magnet_text = FW1_LEFT | FW1_VCENTER | FW1_NOWORDWRAP;
            row->add_child(label);

            auto slider = std::make_shared<GUI::Elements::float_slider>();
            slider->min         = port.soft_min;
            slider->max         = port.soft_max;
            slider->value       = current;
            slider->docking     = GUI::dock::FILL;
            slider->height_size = GUI::size_type::FIXED;
            slider->size        = { 0, 14 };
            slider->y_type      = GUI::pos_y_type::CENTER;
            const bool whole = port.type.M == 3;
            slider->on_change   = [uniform, c, whole](float v)
            {
                if (whole)
                    v = std::round(v);

                std::memcpy(&uniform->value.raw_data[c], &v, sizeof(float));
                uniform->on_change(uniform.get());
            };
            row->add_child(slider);

            panel->add_child(row);
            any_slider = true;
        }
    }

    // No editable constants (only int/bool or geometry inputs): keep the
    // node's default live preview.
    if (!any_slider)
        return MaterialNode::create_editor_window();

    return panel;
}

void MaterialXNode::reset_for()
{
    MaterialNode::reset_for();

    auto* def = MaterialXLibrary::get().find(nodedef);

    if (!def)
        return;

    // A node only runs once every input has been set, and an unconnected
    // input is never set by anyone -- seed those with the nodedef default,
    // exactly as if a constant node were wired in.
    for (size_t i = 0; i < input_parametres.size() && i < def->inputs.size(); i++)
        if (!input_parametres[i]->has_input())
            input_parametres[i]->put(shader_parameter(def->inputs[i].default_hlsl, def->inputs[i].type));
}

void MaterialXNode::operator()(MaterialContext* c)
{
    auto* def = MaterialXLibrary::get().find(nodedef);

    // The registry is rebuilt from the stdlib files at startup; a graph that
    // references a nodedef this build doesn't implement just emits nothing.
    if (!def)
    {
        Log::get() << Log::level_warning << "MaterialX: unknown nodedef " << nodedef << Log::endl;
        return;
    }

    auto mat_graph = static_cast<MaterialFunction*>(owner);

    std::string args;
    std::vector<shader_parameter> values;

    for (size_t i = 0; i < def->inputs.size(); i++)
    {
        auto& port = input_parametres[i];

        // Unconnected float inputs read their editable uniform; connected ones
        // (and the int/bool baked defaults) use the value that arrived.
        auto value = (!port->has_input() && i < uniforms.size() && uniforms[i])
            ? c->create_value(uniforms[i])
            : port->get<shader_parameter>();

        values.push_back(value);

        if (def->inputs[i].type != ShaderParams::get().TEXTURE)
            args += (i ? ", " : "") + coerce(value, def->inputs[i].type);
    }

    if (is_image_category(def->category))
    {
        auto find = [&](const char* input_name)
        {
            for (size_t i = 0; i < def->inputs.size(); i++)
                if (def->inputs[i].name == input_name)
                    return (int)i;

            return -1;
        };

        auto get = [&](const char* input_name, const ShaderParamType& type)
        {
            int i = find(input_name);
            return i < 0 ? std::string() : coerce(values[i], type);
        };

        auto& out_type = def->outputs[0].type;

        // triplanarprojection: the same image sampled along each axis from the
        // position, blended by the normal (MaterialX's NG_triplanarprojection).
        if (def->category == "triplanarprojection")
        {
            static const char* swizzle[] = { "", ".x", ".xy", ".xyz", "" };
            static const char* files[] = { "filex", "filey", "filez" };
            static const char* axis_name[] = { "x", "y", "z" };

            const auto position = get("position", ShaderParams::get().FLOAT3);
            const auto up       = get("upaxis", ShaderParams::get().INT);
            auto weights = mat_graph->add_value(ShaderParams::get().FLOAT3,
                "mx_triplanar_weights(" + get("normal", ShaderParams::get().FLOAT3) + ", " + get("blend", ShaderParams::get().FLOAT1) + ")");

            std::string sum;

            for (int axis = 0; axis < 3; axis++)
            {
                const int slot = find(files[axis]);
                std::string color;

                if (slot >= 0 && input_parametres[slot]->has_input())
                {
                    auto sampled = mat_graph->add_value(ShaderParams::get().FLOAT4,
                        "sample(" + values[slot].name + ", Sampler, mx_triplanar_uv(" + std::to_string(axis) + ", " + position + ", " + up + "), lod)");
                    color = sampled.name + swizzle[out_type.N];
                }
                else
                    color = get("default", out_type);

                sum += (axis ? " + (" : "(") + color + ") * " + weights.name + "." + axis_name[axis];
            }

            output_parametres[0]->put(mat_graph->add_value(out_type, sum));
            return;
        }

        const int file = find("file");

        // Nothing linked to `file` (the seeded value of an unconnected input
        // is not an input): the MaterialX `default`, as if the image were missing.
        if (file < 0 || !input_parametres[file]->has_input())
        {
            output_parametres[0]->put(mat_graph->add_value(out_type, get("default", out_type)));
            return;
        }

        std::string uv = get("texcoord", ShaderParams::get().FLOAT2);

        // tiledimage's nodegraph: ((uv * tiling - offset) / imagesize) * tilesize.
        if (def->category == "tiledimage")
            uv = "(((" + uv + " * " + get("uvtiling", ShaderParams::get().FLOAT2) + " - " + get("uvoffset", ShaderParams::get().FLOAT2)
                + ") / " + get("realworldimagesize", ShaderParams::get().FLOAT2) + ") * " + get("realworldtilesize", ShaderParams::get().FLOAT2) + ")";

        // Same call SamplingNode emits; `Sampler` and `lod` are the shader's own.
        auto sampled = mat_graph->add_value(ShaderParams::get().FLOAT4,
            "sample(" + values[file].name + ", Sampler, " + uv + ", lod)");

        static const char* swizzle[] = { "", ".x", ".xy", ".xyz", "" };
        output_parametres[0]->put(mat_graph->add_value(out_type, sampled.name + swizzle[out_type.N]));
        return;
    }

    if (def->outputs.size() == 1)
    {
        auto res = mat_graph->add_value(def->outputs[0].type, def->function + "(" + args + ")");
        output_parametres[0]->put(res);
        return;
    }

    // Several outputs: declare each, then pass them as trailing out-parameters.
    std::vector<shader_parameter> outs;
    std::string call = def->function + "(" + args;

    for (auto& out : def->outputs)
    {
        outs.push_back(mat_graph->add_value(out.type));
        call += (call.back() == '(' ? "" : ", ") + outs.back().name;
    }

    mat_graph->add_function(call + ")");

    for (size_t i = 0; i < outs.size(); i++)
        output_parametres[i]->put(outs[i]);
}

bool MaterialXNode::set_constant(const std::string& input, const std::vector<float>& values)
{
    auto* def = MaterialXLibrary::get().find(nodedef);

    if (!def)
        return false;

    for (size_t i = 0; i < def->inputs.size() && i < uniforms.size(); i++)
    {
        if (def->inputs[i].name != input || !uniforms[i])
            continue;

        for (int c = 0; c < def->inputs[i].type.N && c < (int)values.size(); c++)
            std::memcpy(&uniforms[i]->value.raw_data[c], &values[c], sizeof(float));

        return true;
    }

    return false;
}

std::vector<float> MaterialXNode::get_constant(const std::string& input) const
{
    auto* def = MaterialXLibrary::get().find(nodedef);
    std::vector<float> res;

    if (!def)
        return res;

    for (size_t i = 0; i < def->inputs.size() && i < uniforms.size(); i++)
    {
        if (def->inputs[i].name != input || !uniforms[i])
            continue;

        res.resize(def->inputs[i].type.N);
        std::memcpy(res.data(), &uniforms[i]->value.raw_data[0], res.size() * sizeof(float));
    }

    return res;
}

::FlowGraph::Input::ptr MaterialXNode::get_input_by_name(const std::string& input)
{
    auto* def = MaterialXLibrary::get().find(nodedef);

    if (def)
        for (size_t i = 0; i < def->inputs.size(); i++)
            if (def->inputs[i].name == input)
                return get_input((int)i);

    return nullptr;
}

// ---- .mtlx import -----------------------------------------------------------

namespace
{
    using OutPtr = ::FlowGraph::Output::ptr;

    // A surface-shader parameter: wired to another node's output, or a constant.
    struct Channel
    {
        OutPtr src;
        std::vector<float> value;
    };

    // Which parameter of each surface shader feeds which output of the
    // material graph. The graph has one base color, metallic, roughness,
    // glow, opacity and normal, plus the lobes and transmission outputs listed
    // below; everything else the shader models is dropped.
    struct SurfaceMapping
    {
        const char* category;
        const char* base_color;
        const char* base_weight;      // multiplies base_color; "" = none
        const char* metalness;
        const char* roughness;
        const char* emission_color;
        const char* emission_weight;  // "" = none
        const char* opacity;
        const char* normal;
        const char* coat;
        const char* coat_roughness;
        const char* sheen;             // weight; gltf_pbr has only a colour, see build_surface
        const char* sheen_roughness;
        const char* sheen_color;       // colour whose saturation sets the sheen tint; "" = white
        const char* anisotropy;        // strength 0..1; "" = none
        const char* anisotropy_rotation; // in turns; "" = none
        const char* subsurface;        // weight
        const char* subsurface_radius; // colour: mean free path per channel
        const char* subsurface_scale;  // float multiplier on the radius
        const char* subsurface_color;  // diffuse colour of the scattering part; "" = none
        const char* transmission;       // weight; "" = none
        const char* transmission_color; // tint / absorption colour
        const char* transmission_depth; // distance over which a solid absorbs to that colour
        const char* ior;
        const char* thin_walled;        // bool: true = thin-walled, false = solid volume
        const char* thickness;          // gltf_pbr: volume thickness, 0 = thin-walled
        const char* alpha_mode;         // gltf_pbr: 0 opaque, 1 mask, 2 blend; "" = decide from the opacity itself
        const char* alpha_cutoff;       // gltf_pbr
        const char* opacity_threshold;  // UsdPreviewSurface: > 0 cuts out at it, 0 blends
        const char* film_weight;        // thin film weight; "" = always on when there is a thickness
        const char* film_thickness;     // nanometres
        const char* film_ior;
    };

    const SurfaceMapping surface_mappings[] =
    {
        { "standard_surface",  "base_color",   "base",        "metalness",      "specular_roughness", "emission_color", "emission",             "opacity",          "normal",          "coat",         "coat_roughness", "sheen",       "sheen_roughness", "sheen_color", "specular_anisotropy", "specular_rotation", "subsurface", "subsurface_radius", "subsurface_scale", "subsurface_color", "transmission", "transmission_color", "transmission_depth", "specular_IOR", "thin_walled", "", "", "", "", "", "thin_film_thickness", "thin_film_IOR" },
        { "open_pbr_surface",  "base_color",   "base_weight", "base_metalness", "specular_roughness", "emission_color", "emission_luminance",   "geometry_opacity", "geometry_normal", "coat_weight",  "coat_roughness", "fuzz_weight", "fuzz_roughness", "fuzz_color", "specular_roughness_anisotropy", "", "subsurface_weight", "subsurface_radius_scale", "subsurface_radius", "subsurface_color", "transmission_weight", "transmission_color", "transmission_depth", "specular_ior", "geometry_thin_walled", "", "", "", "", "thin_film_weight", "thin_film_thickness", "thin_film_ior" },
        { "gltf_pbr",          "base_color",   "",            "metallic",       "roughness",          "emissive",       "emissive_strength",    "alpha",            "normal",          "clearcoat",    "clearcoat_roughness", "sheen_color", "sheen_roughness", "sheen_color", "", "", "", "", "", "", "transmission", "attenuation_color", "attenuation_distance", "ior", "", "thickness", "alpha_mode", "alpha_cutoff", "", "iridescence", "iridescence_thickness", "iridescence_ior" },
        { "UsdPreviewSurface", "diffuseColor", "",            "metallic",       "roughness",          "emissiveColor",  "",                     "opacity",          "normal",          "clearcoat",    "clearcoatRoughness", "",            "", "", "", "", "", "", "", "", "", "", "", "ior", "", "", "", "", "opacityThreshold", "", "", "" },
    };

    class MtlxImporter
    {
        MaterialGraph::ptr graph;
        std::filesystem::path dir;
        std::map<std::string, std::shared_ptr<MaterialXNode>> built;
        std::map<std::string, TextureAsset::ptr> textures;
        std::vector<std::pair<::FlowGraph::Window::ptr, int>> placed;

        void place(const ::FlowGraph::Window::ptr& node, int depth)
        {
            graph->register_node(node);
            placed.push_back({ node, depth });
        }

        // The graph auto-wires UV/position inputs when a node is added; an
        // explicit connection from the file replaces that.
        void unlink_auto(const ::FlowGraph::Input::ptr& port)
        {
            graph->get_texcoord()->unlink(port);
            graph->get_position()->unlink(port);
        }

        static std::string value_string(const MaterialX::InputPtr& in)
        {
            if (in->hasInterfaceName())
                if (auto iface = in->getInterfaceInput())
                    return iface->getResolvedValueString();

            // A <constant> node is its value. It is folded here because a node with
            // no connected input never runs in the graph, so one built as a node
            // would feed the shader a value that was never declared.
            if (auto n = in->getConnectedNode())
                if (n->getCategory() == "constant")
                    if (auto v = n->getInput("value"))
                        return v->getResolvedValueString();

            return in->getResolvedValueString();
        }

        OutPtr texture_source(const std::string& file, bool to_linear)
        {
            std::filesystem::path full = std::filesystem::path(file).is_absolute() ? std::filesystem::path(file) : dir / file;
            auto& asset = textures[full.string()];

            if (!asset)
            {
                auto* raw = new TextureAsset(full);
                raw->try_register();
                asset = raw->get_ptr<TextureAsset>();
            }

            auto node = std::make_shared<TextureAssetNode>(asset, to_linear);
            place(node, 1);
            return node->get_output(0);
        }

        OutPtr output_of(const std::shared_ptr<MaterialXNode>& node, const MxNodeDef& def, const std::string& name)
        {
            for (size_t i = 0; i < def.outputs.size(); i++)
                if (name.empty() || def.outputs[i].name == name)
                    return node->get_output((int)i);

            return node->get_output(0);
        }

        OutPtr build(const MaterialX::NodePtr& node, const std::string& out_name, int depth)
        {
            auto nodedef = node->getNodeDef();
            auto* def = nodedef ? MaterialXLibrary::get().find(nodedef->getName()) : nullptr;

            if (!def)
            {
                Log::get() << Log::level_warning << "MaterialX import: node '" << node->getName() << "' ("
                    << node->getCategory() << ") has no implementation here; its connections are left at defaults" << Log::endl;
                return nullptr;
            }

            auto& mx = built[node->getNamePath()];

            if (!mx)
            {
                mx = std::make_shared<MaterialXNode>(*def);
                place(mx, depth);

                for (size_t i = 0; i < def->inputs.size(); i++)
                    if (auto in = node->getInput(def->inputs[i].name))
                        connect(*mx, *def, i, in, depth + 1);
            }

            return output_of(mx, *def, out_name);
        }

        OutPtr source_of(const MaterialX::InputPtr& in, int depth)
        {
            if (in->hasInterfaceName())
            {
                auto iface = in->getInterfaceInput();
                return iface ? source_of(iface, depth) : nullptr;
            }

            if (!in->hasNodeName() && !in->hasNodeGraphString())
                return nullptr;

            if (auto n = in->getConnectedNode())
            {
                if (n->getCategory() == "constant")
                    return nullptr;   // see value_string

                return build(n, in->getOutputString(), depth);
            }

            if (auto o = in->getConnectedOutput())
                if (auto n = o->getConnectedNode())
                    return build(n, o->getOutputString(), depth);

            return nullptr;
        }

        void connect(MaterialXNode& mx, const MxNodeDef& def, size_t i, const MaterialX::InputPtr& in, int depth)
        {
            auto port = mx.get_input((int)i);
            auto& pd = def.inputs[i];

            if (pd.type == ShaderParams::get().TEXTURE)
            {
                std::string file = value_string(in);

                if (file.empty())
                    return;

                const bool color = def.outputs[0].mx_type == "color3" || def.outputs[0].mx_type == "color4";
                texture_source(file, color)->link(port);
                return;
            }

            if (auto src = source_of(in, depth))
            {
                unlink_auto(port);
                src->link(port);
                return;
            }

            std::string text = value_string(in);

            if (text.empty())
                return;

            if (pd.type.M == 1)
            {
                mx.set_constant(pd.name, parse_floats(text));
                return;
            }

            // int/bool: held as a float uniform like the rest.
            float v = 0;

            try { v = text == "true" ? 1.0f : text == "false" ? 0.0f : std::stof(text); }
            catch (const std::exception&) { return; }

            mx.set_constant(pd.name, { v });
        }

        Channel channel(const MaterialX::NodePtr& shader, const char* name, int depth)
        {
            Channel res;

            if (!*name)
                return res;

            if (auto in = shader->getInput(name))
            {
                if ((res.src = source_of(in, depth)))
                    return res;

                res.value = parse_floats(value_string(in));
            }

            if (res.value.empty())
                if (auto nd = shader->getNodeDef())
                    // Active, not plain getInput: standard_surface's nodedef
                    // inherits its inputs from a versioned parent nodedef.
                    if (auto di = nd->getActiveInput(name))
                        res.value = parse_floats(di->getValueString());

            return res;
        }

        static bool is_one(const Channel& c)
        {
            return !c.src && c.value.size() == 1 && std::abs(c.value[0] - 1.0f) < 1e-6f;
        }

        // color * weight, folded when both are constants and skipped when the
        // weight is a constant 1.
        Channel scale(const Channel& color, const Channel& weight, int depth)
        {
            if (is_one(weight) || (!weight.src && weight.value.empty()))
                return color;

            if (!color.src && !weight.src)
            {
                Channel res = color;

                for (auto& v : res.value)
                    v *= weight.value[0];

                return res;
            }

            auto* def = MaterialXLibrary::get().find("ND_multiply_color3FA");

            if (!def)
                return color;

            auto node = std::make_shared<MaterialXNode>(*def);
            place(node, depth);
            feed(*node, 0, "in1", color);
            feed(*node, 1, "in2", weight);

            Channel res;
            res.src = node->get_output(0);
            return res;
        }

        // mix(a, b, weight): a where weight is 0, b where it is 1. Constants are
        // folded; otherwise MaterialX's own mix node does it.
        Channel lerp_color(const Channel& a, const Channel& b, const Channel& weight, int depth)
        {
            if (!a.src && !b.src && !weight.src && a.value.size() >= 3 && b.value.size() >= 3 && !weight.value.empty())
            {
                const float t = std::clamp(weight.value[0], 0.0f, 1.0f);
                Channel res = a;

                for (int i = 0; i < 3; i++)
                    res.value[i] = a.value[i] + (b.value[i] - a.value[i]) * t;

                return res;
            }

            auto* def = MaterialXLibrary::get().find("ND_mix_color3FA");

            if (!def)
                return a;

            auto node = std::make_shared<MaterialXNode>(*def);
            place(node, depth);
            feed(*node, 0, "fg", b);
            feed(*node, 1, "bg", a);
            feed(*node, 2, "mix", weight);

            Channel res;
            res.src = node->get_output(0);
            return res;
        }

        void feed(MaterialXNode& node, int index, const char* name, const Channel& c)
        {
            if (c.src)
            {
                auto port = node.get_input(index);
                unlink_auto(port);
                c.src->link(port);
            }
            else
                node.set_constant(name, c.value);
        }

        void emit(const Channel& c, const OutPtr& target, int components)
        {
            if (c.src)
            {
                c.src->link(target);
                return;
            }

            if (c.value.empty())
                return;

            if (components == 1)
            {
                auto node = std::make_shared<ScalarNode>(c.value[0]);
                place(node, 0);
                node->get_output(0)->link(target);
                return;
            }

            float v[4] = { c.value[0], c.value[0], c.value[0], 1.0f };

            if (c.value.size() >= 3)
                for (int i = 0; i < 3; i++)
                    v[i] = c.value[i];

            if (c.value.size() >= 4)
                v[3] = c.value[3];

            auto node = std::make_shared<VectorNode>(vec4(v[0], v[1], v[2], v[3]));
            place(node, 0);
            node->get_output(0)->link(target);
        }

        static bool nonzero(const Channel& c)
        {
            if (c.src)
                return true;

            for (float v : c.value)
                if (v != 0.0f)
                    return true;

            return false;
        }

    public:
        MtlxImporter(MaterialGraph::ptr g, std::filesystem::path d) : graph(std::move(g)), dir(std::move(d)) {}

        bool build_surface(const MaterialX::NodePtr& shader)
        {
            const SurfaceMapping* map = nullptr;

            for (auto& m : surface_mappings)
                if (shader->getCategory() == m.category)
                    map = &m;

            if (!map)
            {
                Log::get() << Log::level_warning << "MaterialX import: surface shader '" << shader->getCategory()
                    << "' is not supported (standard_surface, open_pbr_surface, gltf_pbr, UsdPreviewSurface are)" << Log::endl;
                return false;
            }

            const int d = 1;

            auto base_color = scale(channel(shader, map->base_color, d), channel(shader, map->base_weight, d), d);
            emit(channel(shader, map->metalness, d), graph->get_mettalic(), 1);
            emit(channel(shader, map->roughness, d), graph->get_roughness(), 1);

            auto emission = scale(channel(shader, map->emission_color, d), channel(shader, map->emission_weight, d), d);

            if (nonzero(emission))
                emit(emission, graph->get_glow(), 4);

            // Clearcoat: only wired when the layer does something, since the
            // shading model it selects costs a second specular lobe.
            auto coat = channel(shader, map->coat, d);
            const bool coated = nonzero(coat);

            if (coated)
            {
                emit(coat, graph->get_coat(), 1);
                emit(channel(shader, map->coat_roughness, d), graph->get_coat_roughness(), 1);
            }

            // Sheen: a material has one shading model, so a coat wins over it.
            auto sheen = channel(shader, map->sheen, d);

            const bool sheened = !coated && nonzero(sheen);

            if (sheened)
            {
                // gltf_pbr's sheen is a colour with no separate weight: its
                // strongest component stands in for one.
                if (sheen.value.size() > 1)
                    sheen.value = { *std::max_element(sheen.value.begin(), sheen.value.end()) };

                emit(sheen, graph->get_sheen(), 1);
                emit(channel(shader, map->sheen_roughness, d), graph->get_sheen_roughness(), 1);

                // The shading model has one byte for the sheen colour: how far it
                // follows the base colour. A constant colour's saturation is that
                // (white is untinted, a saturated colour is tinted like the base).
                auto colour = channel(shader, map->sheen_color, d);

                if (!colour.src && colour.value.size() >= 3)
                {
                    const float hi = *std::max_element(colour.value.begin(), colour.value.begin() + 3);
                    const float lo = *std::min_element(colour.value.begin(), colour.value.begin() + 3);

                    if (hi > 1e-4f)
                        emit({ nullptr, { (hi - lo) / hi } }, graph->get_sheen_tint(), 1);
                }
            }
            else if (coated && nonzero(sheen))
                Log::get() << Log::level_warning << "MaterialX import: material has both coat and sheen; only the coat is kept" << Log::endl;

            // Anisotropy last: the lowest-priority shading model, so it is only
            // used when neither a coat nor a sheen took the material's one slot.
            bool anisotropic = false;
            auto anisotropy = channel(shader, map->anisotropy, d);

            if (nonzero(anisotropy))
            {
                if (coated || sheened)
                    Log::get() << Log::level_warning << "MaterialX import: material has anisotropy and a coat or sheen; anisotropy is dropped" << Log::endl;
                else
                {
                    emit(anisotropy, graph->get_anisotropy(), 1);
                    emit(channel(shader, map->anisotropy_rotation, d), graph->get_anisotropy_rotation(), 1);
                    anisotropic = true;
                }
            }

            // Subsurface: lowest priority of the shading models. The weight,
            // radius colour and radius scale are separate outputs; the shader
            // packs weight * scale * radius. subsurface_color is not applied --
            // the base colour is what gets blurred.
            auto subsurface = channel(shader, map->subsurface, d);
            bool subsurfaced = false;

            if (nonzero(subsurface))
            {
                if (coated || sheened || anisotropic)
                    Log::get() << Log::level_warning << "MaterialX import: material has subsurface and another shading model; subsurface is dropped" << Log::endl;
                else
                {
                    subsurfaced = true;
                    emit(subsurface, graph->get_subsurface_weight(), 1);
                    emit(channel(shader, map->subsurface_radius, d), graph->get_subsurface_radius(), 4);
                    emit(channel(shader, map->subsurface_scale, d), graph->get_subsurface_scale(), 1);

                    // The scattering part has its own diffuse colour: blend the
                    // base colour towards it by the subsurface weight (the weight
                    // is clamped to 1, as in MaterialX). Only a colour the material sets: the nodedef
                    // default is white, which at weight 1 would replace the base colour with white.
                    if (*map->subsurface_color && shader->getInput(map->subsurface_color))
                        base_color = lerp_color(base_color, channel(shader, map->subsurface_color, d), subsurface, d);
                }
            }

            // Thin film (anodised metal, oil): the lowest-priority shading model. A
            // film weight of zero, or no thickness, is no film.
            auto film = channel(shader, map->film_thickness, d);
            auto film_weight = channel(shader, map->film_weight, d);
            const bool filmed = nonzero(film) && (!*map->film_weight || nonzero(film_weight));

            if (filmed)
            {
                if (coated || sheened || anisotropic || subsurfaced)
                    Log::get() << Log::level_warning << "MaterialX import: material has a thin film and another shading model; the film is dropped" << Log::endl;
                else
                {
                    emit(film, graph->get_thin_film_thickness(), 1);
                    emit(channel(shader, map->film_ior, d), graph->get_thin_film_ior(), 1);
                }
            }

            emit(base_color, graph->get_base_color(), 4);

            // Transmission: the weight being wired is what makes the material
            // translucent (universal_material::resolve_transparency_mode). A
            // solid (not thin-walled) surface gets a positive thickness, which is
            // how the graph tells it from a thin one.
            auto transmission = channel(shader, map->transmission, d);

            if (nonzero(transmission))
            {
                emit(transmission, graph->get_transmission_weight(), 1);
                emit(channel(shader, map->ior, d), graph->get_ior(), 1);
                emit(channel(shader, map->transmission_color, d), graph->get_transmission_color(), 4);
                emit(channel(shader, map->transmission_depth, d), graph->get_transmission_depth(), 1);

                if (*map->thin_walled)
                {
                    auto thin = channel(shader, map->thin_walled, d);

                    if (!thin.src && !thin.value.empty() && thin.value[0] < 0.5f)
                        emit({ nullptr, { 1.0f } }, graph->get_thickness(), 1);
                }
                else if (*map->thickness)
                    emit(channel(shader, map->thickness, d), graph->get_thickness(), 1);
            }

            auto opacity = channel(shader, map->opacity, d);

            // Only wire opacity when it does something; an all-ones constant
            // is the graph's default.
            bool opaque = !opacity.src;

            for (float v : opacity.value)
                opaque &= v >= 0.999f;

            // Cutout (foliage: discard below a threshold) or blend (partial
            // coverage, drawn as a thin translucent layer). glTF and USD say which;
            // otherwise a constant opacity blends and a textured one cuts out.
            enum class Alpha { Auto, Cutout, Blend } alpha = Alpha::Auto;
            float cutoff = 0.5f;

            if (*map->alpha_mode)
            {
                auto mode = channel(shader, map->alpha_mode, d).value;
                const int m = mode.empty() ? 0 : (int)mode[0];

                if (m == 0)
                    opaque = true;
                else if (m == 1)
                {
                    alpha = Alpha::Cutout;
                    auto c = channel(shader, map->alpha_cutoff, d).value;

                    if (!c.empty())
                        cutoff = c[0];
                }
                else
                    alpha = Alpha::Blend;
            }
            else if (*map->opacity_threshold)
            {
                auto t = channel(shader, map->opacity_threshold, d).value;

                if (!t.empty() && t[0] > 0.0f)
                {
                    alpha = Alpha::Cutout;
                    cutoff = t[0];
                }
                else
                    alpha = Alpha::Blend;
            }

            if (!opaque)
            {
                emit(opacity, graph->get_opacity(), 1);

                if (alpha == Alpha::Auto)
                    alpha = opacity.src ? Alpha::Cutout : Alpha::Blend;

                if (alpha == Alpha::Blend)
                    emit({ nullptr, { 0.0f } }, graph->get_opacity_threshold(), 1);
                else if (std::abs(cutoff - 0.5f) > 1e-4f)
                    emit({ nullptr, { cutoff } }, graph->get_opacity_threshold(), 1);
            }

            if (auto normal = shader->getInput(map->normal))
            {
                auto n = normal->getConnectedNode();

                // The graph's normal output takes the tangent-space texel as
                // stored; MaterialX's normalmap node decodes it, so the map
                // goes straight to the output instead.
                if (n && n->getCategory() == "normalmap")
                {
                    if (auto in = n->getInput("in"))
                        if (auto src = source_of(in, d))
                            src->link(graph->get_normals());
                }
                else if (n || normal->hasNodeGraphString())
                    Log::get() << Log::level_warning << "MaterialX import: only normalmap nodes are supported on the normal input" << Log::endl;
            }

            return true;
        }

        // Columns by distance from the graph output, rows in creation order.
        void layout()
        {
            int max_depth = 0;

            for (auto& p : placed)
                max_depth = std::max(max_depth, p.second);

            std::map<int, int> rows;

            for (auto& p : placed)
                p.first->pos = vec2(40.0f + (max_depth - p.second) * 330.0f, 40.0f + rows[p.second]++ * 300.0f);
        }
    };
}

std::vector<std::pair<std::string, MaterialGraph::ptr>> MaterialXLibrary::build_graphs(const std::filesystem::path& file)
{
    std::vector<std::pair<std::string, MaterialGraph::ptr>> result;
    struct Shader { std::string name; MaterialX::NodePtr node; };
    std::vector<Shader> shaders;
    MaterialX::DocumentPtr doc;

    try
    {
        auto lib = MaterialX::createDocument();
        MaterialX::FilePathVec folders;

        for (const char* name : { "libraries/stdlib", "libraries/pbrlib", "libraries/bxdf" })
            if (std::filesystem::exists(library_root / name))
                folders.push_back(MaterialX::FilePath(name));

        MaterialX::loadLibraries(folders, MaterialX::FileSearchPath(library_root.string()), lib);

        doc = MaterialX::createDocument();
        MaterialX::readFromXmlFile(doc, MaterialX::FilePath(file.string()), MaterialX::FileSearchPath(file.parent_path().string()));
        doc->importLibrary(lib);

        for (auto& m : doc->getMaterialNodes())
            if (auto in = m->getInput("surfaceshader"))
                if (auto shader = in->getConnectedNode())
                    shaders.push_back({ m->getName(), shader });

        if (shaders.empty())
            for (auto& n : doc->getNodes())
                if (n->getType() == "surfaceshader")
                    shaders.push_back({ n->getName(), n });
    }
    catch (const std::exception& e)
    {
        Log::get() << Log::level_error << "MaterialX import: cannot read " << file.string() << ": " << e.what() << Log::endl;
        return result;
    }

    if (shaders.empty())
    {
        Log::get() << Log::level_warning << "MaterialX import: " << file.string() << " has no surface material" << Log::endl;
        return result;
    }

    for (auto& shader : shaders)
    {
        auto graph = std::make_shared<MaterialGraph>();
        MtlxImporter importer(graph, file.parent_path());

        if (!importer.build_surface(shader.node))
            continue;

        importer.layout();
        result.push_back({ shader.name, graph });
    }

    return result;
}

size_t MaterialXLibrary::import_file(const std::filesystem::path& file)
{
    size_t count = 0;

    for (auto& [name, graph] : build_graphs(file))
    {
        auto* material = new materials::universal_material(graph);
        material->register_new(std::wstring(name.begin(), name.end()));
        count++;
    }

    Log::get() << Log::level_info << "MaterialX import: " << file.string() << " -> " << count << " material(s)" << Log::endl;
    return count;
}
