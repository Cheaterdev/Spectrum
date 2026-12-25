#pragma once
import Graphics;
import GUI;
import HAL;
import ppl;
import Core;
import FrameGraph;
import FrameGraphDebug;
import TextEngine;

// The items of the Test menu. `ui` and `docker` must outlive the menu.
void fill_test_menu(GUI::Elements::MenuList::ptr test, GUI::UserInterface* ui, GUI::Elements::DockBase* docker);
