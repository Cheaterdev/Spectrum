#include "GraphRender.h"
#include "AssetPreview.h"
#include "SavedFiles.h"
#include "TestMenu.h"

import FrameGraphDebug;

using namespace HAL;

GraphRender::GraphRender()
{
	// The app draws with Quanta and streams its pages; the library defaults stay off so the tests start from the regular
	// path. Streaming must be set before any mesh is acquired.
	Quanta::set_streaming(true);
	Quanta::set_draw_enabled(true);

	// graph is a plain member, already fully constructed (default Graph())
	// by the time this body runs, so it needs this explicit re-parent
	// rather than a Scope wrapping its construction. Without it, it lands
	// as a flat "Graph" sibling under global instead of nested here -- and
	// since Graph's own VariableContext ctor always uses the fixed literal
	// name "Graph" (see FrameGraph.cpp), it's otherwise indistinguishable
	// from AssetRenderer/SceneTextureRenderer's own Graph members.
	graph_context->add_child(&graph);

	NativeWindow::input_handler = this;

	// The window draws its own title bar (NativeWindow::custom_frame): the ribbon's minimise,
	// maximise and close buttons ask for these. Posted to the window thread.
	window_command_handler = [this](WindowCommand command)
		{
			switch (command)
			{
				case WindowCommand::Minimize:         NativeWindow::minimize(); break;
				case WindowCommand::MaximizeRestore: NativeWindow::toggle_maximize(); break;
				case WindowCommand::Close:            NativeWindow::request_close(); break;
			}
		};
	window_maximized = [this] { return NativeWindow::is_maximized(); };

	HAL::SwapChainDesc desc;
	// scRGB; the UI PSOs (ui.prism) are compiled for this format.
	desc.format = HAL::Format::R16G16B16A16_FLOAT;
	desc.fullscreen = nullptr;
	desc.stereo = false;
	desc.window = this;
	desc.oversized = true;
	swap_chain = std::make_shared<HAL::SwapChain>(RenderSystem::get().get_device(), desc);

	set_capture = [this](bool v)
		{
			if (v)
				SetCapture(get_hwnd());
			else
				ReleaseCapture();
		};

	get_clipboard = [this]() { return get_clipboard_text(); };
	set_clipboard = [this](std::wstring_view text) { set_clipboard_text(text); };

	on_resize(get_size());

	{
		GUI::Elements::Image::ptr back(new GUI::Elements::Image);
		back->texture = Skin::get().fill;
		back->texture.tiled = true;
		back->width_size = GUI::SizeType::MatchParent;
		back->height_size = GUI::SizeType::MatchParent;
		add_child(back);
	}

	loading = std::make_shared<LoadingScreen>(NativeWindow::has_custom_frame());
	add_child(loading);
}

void GraphRender::finish_loading()
{
	PROFILE(L"create_editor");
	THREAD_SCOPE(GUI);
	// The window thread hit-tests the tree on mouse input: it must not see it half built.
	auto&& guard = lock();

	GraphicsSystem::get().finish_startup();

	create_editor();
	remove_child(loading);
	loading = nullptr;

	RenderSystem::get().get_device().get_pipeline_reload().start();
}

void GraphRender::finish_streamline()
{
	PROFILE(L"finish_streamline");
	THREAD_SCOPE(GUI);
	auto&& guard = lock();

	swap_chain->attach_streamline();
	dlss_started = true;
	if (viewport_toolbar.panel)
		add_dlss_controls(viewport_toolbar);
}

void GraphRender::create_editor()
{
	log_event("Start UI");
	{
		area.reset(new GUI::Base());
		area->docking = GUI::Dock::Fill;
		add_child(area);

		auto d =std::make_shared<GUI::Elements::DockBase>();
		docker = d;
		d->docking = GUI::Dock::Fill;

		// Material editor / "edit material" / "create material" all used
		// to spawn their own floating window+dock; open them as a page
		// in the center dock instead, the same place "Debug Graph"
		// (below) opens FrameGraphDebug. The manager only ever builds
		// the graph's canvas (create_canvas) -- this is the one place
		// that decides where it's actually hosted.
		GUI::Elements::FlowGraph::Manager::on_open_tab = [this](std::string name, GUI::Base::ptr content) -> GUI::Elements::TabButton::ptr
		{
			return docker->get_tabs()->add_page(name, content);
		};
		{
			log_event("Start Drawer");
			drawer.reset(new SceneViewport());
			drawer->docking = GUI::Dock::Fill;

			// Floating debug-view selector over the viewport: each button sets
			// graph's DebugContext::mode, which repoints what UI_Render composites.
			{
				viewport_toolbar = create_viewport_toolbar(graph);
				if (dlss_started)
					add_dlss_controls(viewport_toolbar);
				drawer->GUI::Base::add_child(viewport_toolbar.panel);
			}

			d->get_tabs()->add_page("Game", drawer);
			log_event("End Drawer");
		}

		{
		}

		{
			GUI::Elements::ListBox::ptr l(new GUI::Elements::ListBox());
			auto dock = d->get_dock(GUI::Dock::Bottom);
			dock->size = { 100, 100 };
			area->add_child(d);
			dock->get_tabs()->add_page("TaskViewer", std::make_shared<GUI::Elements::Debug::TaskViewer>());

			{
				auto b = std::make_shared<GUI::Base>();

				auto folders = std::make_shared<GUI::Elements::TreeView<VariableContext>>();
				folders->size = { 200, 150 };
				folders->docking = GUI::Dock::Left;

				auto table = std::make_shared<GUI::Base>();
				table->docking = GUI::Dock::Fill;

				b->add_child(folders);
				b->add_child(table);

				folders->on_select = [this, table](VariableContext* elem)
					{
						table->remove_all();

						for (auto v : elem->variables)
						{
							auto property = GUI::Elements::create_property(*v);
							table->add_child(property);
						}
					};

				folders->init(&VariableContext::get());

				dock->get_tabs()->add_page("Properties", b);
			}
			dock->get_tabs()->add_page("output", std::make_shared<GUI::Elements::Debug::OutputWindow>());
			{
				GUI::Elements::Debug::TimeGraph::ptr t2(new GUI::Elements::Debug::TimeGraph());

				dock->get_tabs()->add_page("Graph", t2);

				frame_flow_graph = std::make_shared<FrameFlowGraph>();

				{
					auto canva = GUI::Elements::FlowGraph::Manager::get().create_canvas(frame_flow_graph);
					auto btn   = dock->get_tabs()->add_page(frame_flow_graph->name, canva);
					GUI::Elements::FlowGraph::Manager::get().register_tab(frame_flow_graph, btn);
				}
			}

			{
				stats_panels.add_pages(*dock->get_tabs());
				dock->size = {100, 230};
			}
		}

		{
			{
				GUI::Elements::MenuStrip::ptr menu(new GUI::Elements::MenuStrip());
				auto edit = menu->add_item("Edit")->get_menu();
				auto help = menu->add_item("Help"); // ->get_menu();

				// The File commands, defined once: the ribbon's File tab shows them, and their
				// shortcuts work through the registry's key hook (installed below).
				commands.add("file.new").title("New").icon(u8"\U0001F4C4").shortcut("Ctrl+N")
					.tooltip("Remove everything from the scene")
					.run([this]()
						{
							add_task([this]()
								{
									if (!drawer) return;
									drawer->scene->remove_all();
								});
						});
				commands.add("file.open").title("Open").icon(u8"\U0001F4C2").shortcut("Ctrl+O")
					.tooltip("Load the scene")
					.run([this]()
						{
							add_task([this]()
								{
									if (!drawer) return;
									try
									{
										load_scene(*drawer->scene);
									}
									catch (const std::exception&)
									{
										message_box("error", "cant open", [](bool)
											{
											});
									}
								});
						});
				commands.add("file.save").title("Save").icon(u8"\U0001F4BE").shortcut("Ctrl+S")
					.tooltip("Save the scene")
					.enabled([this] { return drawer != nullptr; })
					.run([this]()
						{
							if (!drawer) return;
							save_scene(*drawer->scene);
						});
				commands.add("file.import_materialx").title("Import MaterialX...").short_title("Import").icon(u8"\U0001F4E5")
					.tooltip("Import a MaterialX file")
					.run([this]()
						{
							for (auto& path : Application::get().file_open("Choose a MaterialX file", "", "mtlx|*.mtlx|" "all|*.*|" "|"))
								MaterialXLibrary::get().import_file(std::filesystem::path(path));
						});
				commands.add("file.quit").title("Quit").icon(u8"\U0001F6AA").shortcut("Ctrl+Q")
					.run([this]() { on_destroy(); });

				edit->add_item("Debug Graph")->on_click = [this](GUI::Elements::MenuListElement::ptr elem)
					{
						docker->get_tabs()->add_page("GraphDebug", FrameGraphDebug::create_debug_layout(graph));
					};

				auto add = edit->add_item("Add smth")->get_menu();
				add->add_item("Mesh");
				add->add_item("Material");
				add->add_item("Sound");

				// Text-stack playground: an unfiltered EditText (full Unicode, undo,
				// word selection) plus a label mirroring what's typed into it.
				auto test = menu->add_item("Test")->get_menu();

				fill_test_menu(test, this, docker.get());

				GUI::Elements::Debug::OutputWindow::on_open_file = [this](std::string file, int line, int column)
					{
						GUI::Elements::Debug::open_code_editor(*docker, std::move(file), line, column);
					};

				// The ribbon replaces the menu strip. The menus above stay as the list
				// of commands (each item's on_click is what it does); the ribbon shows
				// them as tabs of captioned groups. The strip itself is not added. The
				// old "Help" entry did nothing, so it has no tab.
				{
					using namespace GUI::Elements;

					auto emoji = [](const char8_t* s) { return std::string(reinterpret_cast<const char*>(s)); };
					auto find = [](MenuList::ptr menu_to_search, const char* text) -> MenuListElement::ptr
						{
							for (auto& item : menu_to_search->get_items())
								if (item->text == text)
									return item;
							return nullptr;
						};

					auto rb = std::make_shared<Ribbon>();

					// With the system title bar gone the tab bar is the title bar.
					if (NativeWindow::has_custom_frame())
					{
						rb->set_window_icon("app");
						rb->set_window_controls(true);
						rb->set_window_title("Spectrum");
					}

					auto file_tab = rb->add_tab("File");
					auto scene_group = file_tab->add_group("Scene");
					scene_group->add_command(commands, "file.new");
					scene_group->add_command(commands, "file.open");
					scene_group->add_command(commands, "file.save");
					file_tab->add_group("Import")->add_command(commands, "file.import_materialx");
					auto application_group = file_tab->add_group("Application");
					application_group->add_command(commands, "file.quit");

					// When the window gets narrow the groups with the lowest priority shrink
					// first: the scene commands stay large longest, import goes first.
					scene_group->set_priority(3);
					application_group->set_priority(1);

					auto edit_tab = rb->add_tab("Edit");
					edit_tab->add_group("Debug")->add_menu_item(find(edit, "Debug Graph"), emoji(u8"\U0001F41E"));
					auto create_group = edit_tab->add_group("Create");
					create_group->add_menu_item(find(edit, "Add smth"), emoji(u8"➕"));
					create_group->set_priority(2);

					auto test_tab = rb->add_tab("Test");
					auto editors = test_tab->add_group("Editors");
					editors->set_priority(2);
					editors->add_menu_item(find(test, "Editor"), emoji(u8"✏"));
					editors->add_menu_item(find(test, "Code editor"), emoji(u8"\U0001F4BB"));
					auto demos = test_tab->add_group("Demos");
					demos->add_menu_item(find(test, "Widgets"), emoji(u8"\U0001F9F0"));
					demos->add_menu_item(find(test, "Effects"), emoji(u8"✨"));
					demos->add_menu_item(find(test, "Ribbon demo"), emoji(u8"\U0001F39B"));

					add_child(rb);

					// After the ribbon, so its Alt key mode sees the keys first.
					commands.install_shortcuts(*this);
				}

				// Shows an element's `tooltip` after a short hover (e.g. the
				// code editor's compile errors).
				add_child(std::make_shared<GUI::Elements::TooltipManager>());

				// Timed notifications (GUI::Elements::ToastManager::show from anywhere).
				add_child(std::make_shared<GUI::Elements::ToastManager>());
			}
			{
				GUI::Elements::StatusBar::ptr bar(new GUI::Elements::StatusBar());
				label_fps = GUI::Elements::Label::ptr(new GUI::Elements::Label());
				instance_info = GUI::Elements::Label::ptr(new GUI::Elements::Label());
				label_tiles = GUI::Elements::Label::ptr(new GUI::Elements::Label());
				label_graph_cache = GUI::Elements::Label::ptr(new GUI::Elements::Label());

				bar->add_child(label_fps);
				bar->add_child(label_tiles);
				bar->add_child(label_graph_cache);

				bar->add_child(instance_info);
				instance_info->docking = GUI::Dock::Right;
				label_tiles->margin = { 20, 0, 0, 0 };
				label_graph_cache->margin = { 20, 0, 0, 0 };
				add_child(bar);
			}

			{
				log_event("Start Asset Explorer");
				auto dock = d->get_dock(GUI::Dock::Right);
				GUI::Elements::AssetExplorer::ptr cont(new GUI::Elements::AssetExplorer());
				// Before Asset Explorer: the last page added is the one shown,
				// and the debug view only renders while it's on screen.
				if (drawer)
					dock->get_tabs()->add_page("Debug View", drawer->debug_window);
				dock->get_tabs()->add_page("Asset Explorer", cont);
				dock->size = { 400, 400 };

				install_asset_hooks(this);
				log_event("End Asset Explorer");
			}
		}
	}
}

GraphRender::~GraphRender()
{
}
