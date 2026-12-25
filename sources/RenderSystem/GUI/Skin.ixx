export module GUI:Skin;
import Core;
import :Base;

export struct Skin: public singleton<Skin>
{
    struct Button
    {
        GUI::Texture normal;
        GUI::Texture hover;
        GUI::Texture pressed;
    } default_button, tab_button;

    struct Window
    {
        GUI::Texture active;
        GUI::Texture inactive;

    } default_window, flow_window, flow_comment;


    struct TabStrip
    {
        GUI::Texture normal;

    } default_tab_strip;

    struct ImagePanel
    {
        GUI::Texture normal;
		GUI::Texture hover;

    } default_image_panel;

    struct ComboBox
    {
        GUI::Texture normal;
        GUI::Texture hover;
        GUI::Texture pressed;
    } default_combo_box;

    struct StatusBar
    {
        GUI::Texture normal;

    } default_status_bar;

    struct CheckBox
    {
        GUI::Texture normal;
        GUI::Texture checked;

    } default_check_box, default_option_box;

    struct EditBox
    {
        GUI::Texture normal;
        GUI::Texture cursor;


    } default_edit_box;

  struct CircleSelector
    {
        GUI::Texture main;
        GUI::Texture inner;
   
    } default_circle_selector;


  GUI::Texture window_close_button;
  GUI::Texture background;
  GUI::Texture tree_opened;
  GUI::Texture tree_closed;
  GUI::Texture debug_back;
  GUI::Texture down;
  GUI::Texture shadow;
  GUI::Texture virtual_texture;
  GUI::Texture edit;
  GUI::Texture fill;


    Skin();
};

