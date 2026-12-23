#pragma once
import Graphics;
import GUI;
import HAL;
import ppl;
import Core;
import FrameGraph;
import FrameGraphDebug;
import TextEngine;

// Multiline rich text: a source file with syntax colors, plus
// Ctrl+B / Ctrl+I and right-click > Color for formatting. Opened
// from Test > Code editor and from file links in the output log
// (line/column 1-based, 0 = don't move the caret).
void open_code_editor(GUI::Elements::dock_base& docker, std::string file_name, int line, int column);

// The items of the Test menu. `ui` and `docker` must outlive the menu.
void fill_test_menu(GUI::Elements::menu_list::ptr test, GUI::user_interface* ui, GUI::Elements::dock_base* docker);
