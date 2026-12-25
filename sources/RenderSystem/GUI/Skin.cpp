module GUI:Skin;

import Graphics;

#define STRINGIFY(x) #x
#define PPCAT_NX(A, B) A ## B

#define GUI_TEXTURE(name) \
    EngineAsset<TextureAsset> name(PPCAT_NX(L,#name), [] { \
		return new TextureAsset(to_path(L"textures/gui/" STRINGIFY(name) ".png")); \
    });

namespace EngineAssets
{
	GUI_TEXTURE(button)
		GUI_TEXTURE(button_hover)
		GUI_TEXTURE(button_pressed)
		GUI_TEXTURE(tab_button_back)
		GUI_TEXTURE(tab_button_hover)
		GUI_TEXTURE(tab_button)
		GUI_TEXTURE(window_active)
		GUI_TEXTURE(combo)
		GUI_TEXTURE(combo_hover)
		GUI_TEXTURE(combo_pressed)
		GUI_TEXTURE(tab)
		GUI_TEXTURE(tab_strip)
		GUI_TEXTURE(check_normal)
		GUI_TEXTURE(check_checked)
		GUI_TEXTURE(option_normal)
		GUI_TEXTURE(option_checked)
		GUI_TEXTURE(flow_window_active)
		GUI_TEXTURE(flow_window)
		GUI_TEXTURE(flow_comment)
		GUI_TEXTURE(item_normal)
		GUI_TEXTURE(item_hover)
		GUI_TEXTURE(edit)
		GUI_TEXTURE(circle)
		GUI_TEXTURE(circle_inner)
		GUI_TEXTURE(window_close)
		GUI_TEXTURE(tree_opened)
		GUI_TEXTURE(tree_closed)
		GUI_TEXTURE(down)
		GUI_TEXTURE(background)
		GUI_TEXTURE(debug_back)
		GUI_TEXTURE(virtualtex)
		GUI_TEXTURE(shadow)
		GUI_TEXTURE(back_fill)
}

Skin::Skin()
{
	default_button.normal.texture = EngineAssets::button.get_asset()->get_texture()->texture_2d();
	default_button.normal.padding = { 3, 3, 3, 3 };
	default_button.hover.texture = EngineAssets::button_hover.get_asset()->get_texture()->texture_2d();
	default_button.hover.padding = { 3, 3, 3, 3 };
	default_button.pressed.texture = EngineAssets::button_pressed.get_asset()->get_texture()->texture_2d();
	default_button.pressed.padding = { 3, 3, 3, 3 };
	tab_button.normal.texture = EngineAssets::tab_button_back.get_asset()->get_texture()->texture_2d();
	tab_button.normal.padding = { 3, 3, 3, 3 };
	tab_button.hover.texture = EngineAssets::tab_button_hover.get_asset()->get_texture()->texture_2d();
	tab_button.hover.padding = { 3, 3, 3, 3 };
	tab_button.pressed.texture = EngineAssets::tab_button.get_asset()->get_texture()->texture_2d();
	tab_button.pressed.padding = { 3, 3, 3, 3 };
	default_tab_strip.normal.texture = EngineAssets::tab_strip.get_asset()->get_texture()->texture_2d();
	default_tab_strip.normal.padding = { 0, 0, 0, 3 };
	default_window.active.texture = EngineAssets::window_active.get_asset()->get_texture()->texture_2d();
	default_window.active.padding = { 11, 40, 13, 13 };
	default_window.active.margins = { 12, 11, 11, 10 };
	default_combo_box.normal.texture = EngineAssets::combo.get_asset()->get_texture()->texture_2d();
	default_combo_box.normal.padding = { 3, 3, 32, 3 };
	default_combo_box.hover.texture = EngineAssets::combo_hover.get_asset()->get_texture()->texture_2d();
	default_combo_box.hover.padding = { 3, 3, 32, 3 };
	default_combo_box.pressed.texture = EngineAssets::combo_pressed.get_asset()->get_texture()->texture_2d();
	default_combo_box.pressed.padding = { 3, 3, 32, 3 };
	default_status_bar.normal.texture = EngineAssets::tab.get_asset()->get_texture()->texture_2d();
	default_check_box.normal.texture = EngineAssets::check_normal.get_asset()->get_texture()->texture_2d();
	default_check_box.checked.texture = EngineAssets::check_checked.get_asset()->get_texture()->texture_2d();
	default_option_box.normal.texture = EngineAssets::option_normal.get_asset()->get_texture()->texture_2d();
	default_option_box.checked.texture = EngineAssets::option_checked.get_asset()->get_texture()->texture_2d();
	flow_window.active.texture = EngineAssets::flow_window_active.get_asset()->get_texture()->texture_2d();
	flow_window.active.padding = { 11, 40, 13, 13 };
	flow_window.active.margins = { 12, 11, 11, 10 };
	flow_window.inactive.texture = EngineAssets::flow_window.get_asset()->get_texture()->texture_2d();
	flow_window.inactive.padding = { 11, 40, 13, 13 };
	flow_window.inactive.margins = { 12, 11, 11, 10 };
	flow_comment.active.texture = EngineAssets::flow_comment.get_asset()->get_texture()->texture_2d();
	flow_comment.active.padding = { 11, 40, 13, 13 };
	flow_comment.active.margins = { 12, 11, 11, 10 };
	default_image_panel.normal.texture = EngineAssets::item_normal.get_asset()->get_texture()->texture_2d();
	default_image_panel.normal.padding = { 9, 9, 9, 9 };

	default_image_panel.hover.texture = EngineAssets::item_hover.get_asset()->get_texture()->texture_2d();
	default_image_panel.hover.padding = { 9, 9, 9, 9 };



	default_edit_box.normal.texture = EngineAssets::edit.get_asset()->get_texture()->texture_2d();
	default_edit_box.normal.padding = { 14, 14, 14, 14 };


	default_circle_selector.main.texture = EngineAssets::circle.get_asset()->get_texture()->texture_2d();
	default_circle_selector.inner.texture = EngineAssets::circle_inner.get_asset()->get_texture()->texture_2d();

	window_close_button = EngineAssets::window_close.get_asset()->get_texture()->texture_2d();
	background = EngineAssets::background.get_asset()->get_texture()->texture_2d();
	tree_opened = EngineAssets::tree_opened.get_asset()->get_texture()->texture_2d();
	tree_closed = EngineAssets::tree_closed.get_asset()->get_texture()->texture_2d();
	debug_back = EngineAssets::item_hover.get_asset()->get_texture()->texture_2d();
	debug_back.padding = { 16,16,16,16 };
	down = EngineAssets::down.get_asset()->get_texture()->texture_2d();
	virtual_texture = EngineAssets::virtualtex.get_asset()->get_texture()->texture_2d();
	shadow = EngineAssets::shadow.get_asset()->get_texture()->texture_2d();
	fill = EngineAssets::back_fill.get_asset()->get_texture()->texture_2d();

	edit  = EngineAssets::back_fill.get_asset()->get_texture()->texture_2d();
	edit.padding = { 5, 5, 5, 5 };
	virtual_texture.padding = { 5, 5, 5, 5 };

	shadow.padding = { 9, 9, 9, 9 };
}