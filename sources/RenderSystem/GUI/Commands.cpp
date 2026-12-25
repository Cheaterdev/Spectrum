module GUI:Commands;

namespace
{
    std::string lower(std::string_view text)
    {
        std::string result(text);
        for (auto& ch : result)
            ch = char(std::tolower(static_cast<unsigned char>(ch)));
        return result;
    }

    std::string_view trim(std::string_view text)
    {
        while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())))
            text.remove_prefix(1);
        while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())))
            text.remove_suffix(1);
        return text;
    }

    struct NamedKey
    {
        const char* name;
        KeyCode     code;
    };

    // The keys that are not a single letter or digit.
    constexpr NamedKey named_keys[] =
    {
        { "backspace", KeyCode::Back }, { "tab", KeyCode::Tab }, { "enter", KeyCode::Return }, { "esc", KeyCode::Escape }, { "space", KeyCode::Space },
        { "pageup", KeyCode::PageUp }, { "pagedown", KeyCode::PageDown }, { "end", KeyCode::End }, { "home", KeyCode::Home },
        { "left", KeyCode::Left }, { "up", KeyCode::Up }, { "right", KeyCode::Right }, { "down", KeyCode::Down },
        { "insert", KeyCode::Insert }, { "delete", KeyCode::Delete },
    };

    // Other spellings of the same keys.
    constexpr NamedKey aliases[] =
    {
        { "bksp", KeyCode::Back }, { "return", KeyCode::Return }, { "escape", KeyCode::Escape },
        { "pgup", KeyCode::PageUp }, { "pgdn", KeyCode::PageDown }, { "ins", KeyCode::Insert }, { "del", KeyCode::Delete },
    };
}

namespace GUI
{
    std::optional<KeyChord> KeyChord::parse(std::string_view text)
    {
        KeyChord chord;
        bool has_key = false;

        size_t start = 0;
        while (start <= text.size())
        {
            const size_t end = text.find('+', start);
            const std::string part = lower(trim(text.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start)));
            start = end == std::string_view::npos ? text.size() + 1 : end + 1;

            if (part.empty())
                return std::nullopt;

            if (part == "ctrl" || part == "control") { chord.ctrl = true; continue; }
            if (part == "shift")                     { chord.shift = true; continue; }
            if (part == "alt")                       { chord.alt = true; continue; }

            // One key only.
            if (has_key)
                return std::nullopt;

            KeyCode code = KeyCode::None;

            if (part.size() == 1 && std::isalnum(static_cast<unsigned char>(part[0])))
                code = KeyCode(std::toupper(static_cast<unsigned char>(part[0])));   // letters and digits: their ASCII codes
            else if (part.size() >= 2 && part[0] == 'f' && std::all_of(part.begin() + 1, part.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)); }))
            {
                const int number = std::atoi(part.c_str() + 1);
                if (number >= 1 && number <= 12)
                    code = KeyCode(std::to_underlying(KeyCode::F1) + number - 1);
            }

            if (code == KeyCode::None)
                for (auto& k : named_keys)
                    if (part == k.name)
                        code = k.code;

            if (code == KeyCode::None)
                for (auto& k : aliases)
                    if (part == k.name)
                        code = k.code;

            if (code == KeyCode::None)
                return std::nullopt;

            chord.key = code;
            has_key = true;
        }

        if (!has_key)
            return std::nullopt;

        return chord;
    }

    std::string KeyChord::to_string() const
    {
        std::string result;
        if (ctrl)  result += "Ctrl+";
        if (shift) result += "Shift+";
        if (alt)   result += "Alt+";

        if (is_letter_or_digit(key))
            result += char(key);
        else if (key >= KeyCode::F1 && key <= KeyCode::F12)
            result += "F" + std::to_string(std::to_underlying(key) - std::to_underlying(KeyCode::F1) + 1);
        else
        {
            std::string name = "?";
            for (auto& k : named_keys)
                if (k.code == key)
                {
                    name = k.name;
                    name[0] = char(std::toupper(static_cast<unsigned char>(name[0])));
                    break;
                }
            result += name;
        }

        return result;
    }

    std::string Command::get_tooltip() const
    {
        std::string text = tooltip_text.empty() ? get_title() : tooltip_text;

        if (chord)
            text += " (" + chord->to_string() + ")";

        return text;
    }

    bool Command::execute() const
    {
        if (!run_fn || !is_enabled())
            return false;

        run_fn();
        return true;
    }

    Command& CommandRegistry::add(std::string id)
    {
        for (auto& c : commands)
            if (c->get_id() == id)
                return *c;

        commands.push_back(std::make_shared<Command>(std::move(id)));
        return *commands.back();
    }

    Command::ptr CommandRegistry::find(std::string_view id) const
    {
        for (auto& c : commands)
            if (c->get_id() == id)
                return c;

        return nullptr;
    }

    bool CommandRegistry::run(std::string_view id) const
    {
        auto c = find(id);
        return c && c->execute();
    }

    Command::ptr CommandRegistry::find_shortcut(const KeyChord& chord) const
    {
        for (auto& c : commands)
            if (c->get_shortcut() && *c->get_shortcut() == chord)
                return c;

        return nullptr;
    }

    void CommandRegistry::install_shortcuts(UserInterface& ui)
    {
        if (!hook_owner)
            hook_owner = std::make_shared<Base>();

        ui.add_key_hook(hook_owner, [this, &ui](KeyAction action, KeyCode key, KeyMods mods)
        {
            return dispatch(ui, action, key, mods);
        });
    }

    bool CommandRegistry::dispatch(UserInterface& ui, KeyAction action, KeyCode key, KeyMods mods) const
    {
        // Key presses only (not releases or the MousePress a hook gets), and not while
        // the ribbon's Alt mode is reading the keyboard.
        if (action != KeyAction::Down || key <= KeyCode::None || ui.keys_captured)
            return false;

        // A modifier on its own is not a shortcut.
        if (key == KeyCode::Shift || key == KeyCode::Control || key == KeyCode::Alt)
            return false;

        const KeyChord chord = { key, mods.ctrl, mods.shift, mods.alt };
        auto c = find_shortcut(chord);

        if (!c || !c->is_enabled())
            return false;

        // A plain key in a text field is typing.
        if (!chord.ctrl && !chord.alt && ui.has_focused_element())
            return false;

        return c->execute();
    }
}
