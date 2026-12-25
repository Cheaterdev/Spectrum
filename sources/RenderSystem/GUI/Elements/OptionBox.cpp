module GUI:OptionBox;
import :Renderer;
import :CheckBoxText;

GUI::Elements::CheckBoxText::ptr GUI::Elements::OptionGroup::create_option(bool value)
{
    CheckBoxText::ptr result(new CheckBoxText());
    result->docking = GUI::Dock::Top;
    result->get_check()->set_checked(value);
    add_option(result->get_check());
    return result;
}

GUI::Elements::ToggleSwitch::ptr GUI::Elements::OptionGroup::add_option(ToggleSwitch::ptr obj)
{
    all.push_back(obj);
    obj->allow_uncheck = false;
    obj->on_toggle = [this, obj](bool value) { if (value) on_check(obj); };
    return obj;
}

GUI::Elements::OptionGroup::OptionGroup()
{
}

GUI::Elements::OptionGroup::~OptionGroup()
{
}

void GUI::Elements::OptionGroup::on_check(ToggleSwitch::ptr obj)
{
    for (auto& c : all)
    {
        if (c != obj)
            c->set_checked(false);
    }
}
