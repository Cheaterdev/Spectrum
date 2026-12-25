module Graphics:AssetExplorer;
import :Materials.UniversalMaterial;
import :Materials.MaterialX;
import :Materials.PreviewSession;
import :MeshAsset;
import :BinaryAsset;
import :FontAsset;
import Core;

import GUI;
import ppl;   // concurrency::task; MSVC gets it textually

namespace GUI
{
	namespace Elements
	{
		class DummyContext :public ::FlowGraph::GraphContext
		{

		};
		using DummyOptions = ::FlowGraph::ContextOptions<DummyContext>;

		class DummyNode : public DummyOptions::NodeType, public GUI::Elements::FlowGraph::VisualGraph
		{
			virtual  void operator()(DummyOptions::ContextType* type)
			{

			};
		public:
			DummyNode()
			{

				register_input(/*::FlowGraph::data_types::INT,*/ "Ref")->only_one_input = false;
				register_output(/*::FlowGraph::data_types::INT,*/ "Ref");
			}
			using ptr = std::shared_ptr<DummyNode>;
			GUI::Elements::Image::ptr img_inner;
			AssetStorage::ptr asset_storage;

			GUI::Base::ptr create_editor_window() override
			{
				GUI::Elements::Image::ptr img(new GUI::Elements::Image);
				img->texture = Skin::get().shadow;

				img->padding = img->texture.padding;
				img->width_size = GUI::SizeType::MatchChildren;
				img->height_size = GUI::SizeType::MatchChildren;
				//   img->size = { 64, 64 };
				img_inner.reset(new GUI::Elements::Image);


				img_inner->texture.texture = asset_storage->get_preview()->texture_2d();
				img_inner->docking = GUI::Dock::Top;
				img_inner->size = { 128, 128 };
				img->add_child(img_inner);
				return img;
			}



		};
		bool AssetItem::on_mouse_action(MouseAction action, MouseButton button, vec2 pos)
		{
			if (action == MouseAction::Up && button == MouseButton::Right)
			{
				auto loaded_asset = asset->get_asset();
				if (!loaded_asset) return true;
				MenuList::ptr menu(new MenuList());
				if (loaded_asset->get_ptr<MaterialAsset>())
					menu->add_item("Edit")->on_click = [this](MenuListElement::ptr e)
				{
					if (!asset->get_asset()) return;

					auto material = asset->get_asset()->get_ptr<MaterialAsset>();

					if (material)
					{
						auto universal = std::dynamic_pointer_cast<Materials::UniversalMaterial>(material);

						if (universal)
						{
							auto g       = universal->get_graph();
							auto content = Materials::open_material_editor(g);

							TabButton::ptr btn;
							if (FlowGraph::Manager::on_open_tab)
								btn = FlowGraph::Manager::on_open_tab(g->name, content);
							else
							{
								Window::ptr wnd(new Window);
								user_ui->add_child(wnd);
								DockBase::ptr dock(new DockBase);
								wnd->add_child(dock);
								btn = dock->get_tabs()->add_page(g->name, content);
								wnd->pos = { 200, 200 };
								wnd->size = { 300, 300 };
							}
							FlowGraph::Manager::get().register_tab(g, btn);
						}
					}
				};
				auto texture  = loaded_asset->get_ptr<TextureAsset>();
				auto binary   = loaded_asset->get_ptr<BinaryAsset>();
				auto font     = loaded_asset->get_ptr<FontAsset>();
				auto mesh     = loaded_asset->get_ptr<MeshAsset>();
				auto material = loaded_asset->get_ptr<MaterialAsset>();

				if (texture)
					menu->add_item("Compress")->on_click = [this](MenuListElement::ptr e)
				{
					auto texture = asset->get_asset()->get_ptr<TextureAsset>();
					texture->compress();
				};

				if ((texture || binary || font || mesh || material) && on_open_preview)
					menu->add_item("Preview")->on_click = [this](MenuListElement::ptr e)
				{
					if (on_open_preview) on_open_preview(asset->get_asset());
				};

				menu->add_item("Refresh thumbnail")->on_click = [this](MenuListElement::ptr e)
				{
					asset->update_preview();
				};

				menu->add_item("Reload")->on_click = [this](MenuListElement::ptr e)
				{
					asset->get_asset()->reload_resource();
				};

				menu->add_item("Show references")->on_click = [this](MenuListElement::ptr e)
				{

					DummyOptions::GraphType::ptr graph(new DummyOptions::GraphType());

					graph->register_input(/*::FlowGraph::data_types::INT, */"Ref");

					std::function<void(::FlowGraph::Parameter::ptr, AssetStorage::ptr)> generate_references;


					std::map<AssetStorage::ptr, DummyNode::ptr> ready_nodes;
					generate_references = [&generate_references, &graph, &ready_nodes](::FlowGraph::Parameter::ptr prm, AssetStorage::ptr asset)
					{	auto references = asset->get_references();

					for (auto& ref : references)
					{

						auto asset_storage = AssetManager::get().get_storage(ref);
						if (!asset_storage)
							continue;

						DummyNode::ptr& node = ready_nodes[asset_storage];

						if (!node)
						{
							node.reset(new DummyNode());
							node->name = convert(asset_storage->get_name());
							node->asset_storage = asset_storage;
							graph->register_node(node);
							generate_references(node->get_output(0), asset_storage);
						}



						prm->link(node->get_input(0));



					}

					};
					generate_references(graph->get_input(0), asset);

					run_on_ui([this, graph]()
						{
							Window::ptr wnd(new Window);
							user_ui->add_child(wnd);
							DockBase::ptr dock(new DockBase);
							wnd->add_child(dock);
							auto canva = FlowGraph::Manager::get().create_canvas(graph);
							auto btn   = dock->get_tabs()->add_page(graph->name, canva);
							FlowGraph::Manager::get().register_tab(graph, btn);
							wnd->pos = { 200, 200 };
							wnd->size = { 300, 300 };
						});

				};

				menu->pos = vec2(pos);
				menu->self_open(user_ui);
			}

			return true;
		}


		void GUI::Elements::AssetItem::draw(Context& c)
		{
			if (is_hovered())
				back_im->texture = hover;

			else //if (is_hovered())
				//back_im->texture = hover;
		//	else
				back_im->texture = back;

			const bool broken = asset->is_broken();
			back_im->texture.mul_color = broken ? float4(1.0f, 0.35f, 0.35f, 1.0f) : float4(1, 1, 1, 1);
			back_im->texture.add_color = broken ? float4(0.3f, 0, 0, 0) : float4(0, 0, 0, 0);
			im->texture.mul_color = back_im->texture.mul_color;
			name->color = broken ? float4(1.0f, 0.45f, 0.45f, 1.0f) : float4(1, 1, 1, 1);

			// if (asset->need_update_preview())
			//  asset->update_preview();
			//   im->texture = asset->get_preview();
		}

		GUI::Elements::AssetItem::AssetItem(AssetStorage::ptr asset)
		{
			size = { 64, 64 };

			back = Skin::get().default_image_panel.normal;
			hover = Skin::get().default_image_panel.hover;
			this->asset = asset;
			GUI::Elements::Image::ptr img(new GUI::Elements::Image);
			img->texture = Skin::get().default_image_panel.normal;
			img->padding = { 9, 9, 9, 9 };
			img->docking = GUI::Dock::Fill;
			add_child(img);

			back_im = img;
			im.reset(new Image());
			im->docking = GUI::Dock::Fill;
			im->width_size = GUI::SizeType::Square;
			im->margin = { 5,5,5,5 };
			img->add_child(im);
			name.reset(new Label());
			name->text = convert(asset->get_name());
			name->docking = GUI::Dock::Fill;
			name->y_type = PosYType::Bottom;
			name->height_size = SizeType::Fixed;
			img->add_child(name);
			set_package("asset");
			auto i = im;
			asset->on_preview.register_handler(this, [i](const HAL::Texture::ptr& preview)
				{
							  if (preview)
					i->texture = preview->texture_2d();
				});
		}

		GUI::Elements::AssetExplorer::AssetExplorer()
		{
			auto assets = AssetManager::get().get_assets();
			docking = GUI::Dock::Fill;
			table.reset(new GUI::Elements::Container());
			table->docking = GUI::Dock::Fill;
			//table->draw_helper = true;
			add_child(table);
			table->contents->width_size = SizeType::MatchParent;
			/*      for (auto a : assets)
				  {
					  AssetItem::ptr elem(new AssetItem(a));
					  table->add_child(elem);
				  }*/
			stat_bar.reset(new GUI::Elements::StatusBar());
			add_child(stat_bar);
			GUI::Elements::Button::ptr add_but(new GUI::Elements::Button());
			add_but->get_label()->text = "+";
			add_but->height_size = SizeType::MatchParent;
			add_but->width_size = SizeType::Square;
			stat_bar->add_child(add_but);
			add_but->on_click = [this](Button::ptr but)
			{
				MenuList::ptr menu(new MenuList());
				menu->add_item("Import asset")->on_click = [this](MenuListElement::ptr e)
				{

					auto files = Application::get().file_open("Choose your destiny", "", "dds|*.dds|" "png|*.png|" "jpg|*.jpg|"  "obj|*.obj|" "fbx|*.fbx|" "glb|*.glb|" "gltf|*.gltf|" "blend|*.blend|" "mtlx|*.mtlx|" "ttf|*.ttf|" "otf|*.otf|"  "all|*.*|"   "|");

					struct MaterialInfo
					{
						TextureAsset::ptr albedo;
						TextureAsset::ptr metallic;
						TextureAsset::ptr roughness;
						TextureAsset::ptr height;
						TextureAsset::ptr normals;

						void create()
						{
							MaterialGraph::ptr graph(new MaterialGraph);


							if (albedo)
							{
								auto value_node = make_sampling_node(graph.get(), albedo, true);
								value_node->get_output(0)->link(graph->get_base_color());
							}

							if (roughness)
							{
								auto value_node = make_sampling_node(graph.get(), roughness);
								value_node->get_output(1)->link(graph->get_roughness());
							}

							if (metallic)
							{
								auto value_node = make_sampling_node(graph.get(), metallic);
								value_node->get_output(1)->link(graph->get_mettalic());
							}

							if (normals)
							{
								auto value_node = make_sampling_node(graph.get(), normals);
								value_node->get_output(0)->link(graph->get_normals());
							}

							if (height)
							{
								auto mul_node = std::make_shared<MulNode>();
								auto scalar_node = std::make_shared<ScalarNode>(1.0f);
								auto value_node = make_sampling_node(graph.get(), height);
								graph->register_node(mul_node);
								graph->register_node(scalar_node);

								value_node->get_output(1)->link(mul_node->get_input(0));
								scalar_node->get_output(0)->link(mul_node->get_input(1));

								mul_node->get_output(0)->link(graph->get_tess_displacement());

							}

							Materials::UniversalMaterial* m = (new Materials::UniversalMaterial(graph));
							//m->generate_material();
							m->register_new();

						}
					};

					auto mat_info = std::make_shared<MaterialInfo>();
					std::vector<concurrency::task<void>> tasks;
					tasks.reserve(files.size());
					for (auto s : files)
					{

						// Not lower-cased like the rest: the importer resolves the
						// textures the file names relative to this path.
						if (to_lower(s.substr(s.find_last_of(".") + 1)) == "mtlx")
						{
							MaterialXLibrary::get().import_file(std::filesystem::path(s));
							continue;
						}

						if (const auto dot = to_lower(s.substr(s.find_last_of(".") + 1)); dot == "ttf" || dot == "otf")
						{
							(new FontAsset(convert(s)))->try_register();
							continue;
						}

						s = to_lower(s);
						std::string ext = to_lower(s.substr(s.find_last_of(".") + 1));

						if (ext == "png" || ext == "jpg" || ext == "jpeg" || ext == "dds" || ext == "tga")
							tasks.emplace_back(concurrency::create_task([s, mat_info]() {
							auto asset = (new TextureAsset(convert(s)));
							asset->try_register();

							if (s.contains("albedo") || s.contains("diff") || s.contains("alb") || s.contains("base") || s.contains("color"))
								mat_info->albedo = asset->get_ptr<TextureAsset>();

							if (s.contains("metal"))
								mat_info->metallic = asset->get_ptr<TextureAsset>();

							if (s.contains("rough"))
								mat_info->roughness = asset->get_ptr<TextureAsset>();


							if (s.contains("height"))
								mat_info->height = asset->get_ptr<TextureAsset>();

							if (s.contains("normal"))
								mat_info->normals = asset->get_ptr<TextureAsset>();



								}));
						else
							//   if (ext == "blend" || ext == "obj" || ext == "3ds" || ext == "dae" || ext == "fbx" || ext == "rw4" || ext == "stl")
							concurrency::create_task([this, s]()
								{

									auto context = std::make_shared<UILoadingContext>();
									context->ui = user_ui->get_ptr<GUI::UserInterface>();
									(new MeshAsset(convert(s), context))->try_register();
								});
						ext = "";
					}

					when_all(begin(tasks), end(tasks)).then([mat_info, this]() {

						bool any = !!mat_info->albedo || !!mat_info->metallic || !!mat_info->roughness || !!mat_info->height || !!mat_info->normals;
						if (any)
							user_ui->message_box("Import", "Create a material from the imported textures?",[mat_info](bool v) {
							if (v)
								mat_info->create();
								});
						});


				};
				menu->add_item("Compress All")->on_click = [this](MenuListElement::ptr e)
				{
					//    auto first_task = create_task([]() {});
					for (auto& a : AssetManager::get().get_assets())
					{
						if (a.second->get_type() == AssetType::Texture)
						{
							auto loaded = a.second->get_asset();
							if (!loaded)
								continue;
							auto texture = loaded->get_ptr<TextureAsset>();
							//     first_task.then([texture]()
							// {
							texture->compress();
							//  });
							// break;
						}
					}
				};

				menu->pos = vec2(but->get_render_bounds().pos);
				menu->self_open(user_ui);

			};
			AssetManager::get().add_listener(this);
			GUI::Elements::Button::ptr save_all_but(new GUI::Elements::Button());
			save_all_but->get_label()->text = "SAVE";
			save_all_but->height_size = SizeType::MatchParent;
			save_all_but->width_size = SizeType::Fixed;
			save_all_but->size={44,2};
			stat_bar->add_child(save_all_but);
			save_all_but->on_click = [this](Button::ptr but)
			{
				AssetManager::get().save_all(false);
			};

			GUI::Elements::ComboBox::ptr filter_combo(new GUI::Elements::ComboBox());
			filter_combo->add_item("all");
			filter_combo->add_item("textures");
			filter_combo->add_item("materials");
			filter_combo->add_item("meshes");
			filter_combo->size = { 100, 20 };
			stat_bar->add_child(filter_combo);

			auto folders = std::make_shared<GUI::Elements::TreeView<FolderItem>>();
			folders->size = { 128, 150 };
			folders->docking = GUI::Dock::Left;
			add_child(folders);

			GUI::Elements::Image::ptr divider(new 	GUI::Elements::Image());
			divider->size = { 2, 2 };
			divider->docking = GUI::Dock::Left;
			divider->texture = Skin::get().default_status_bar.normal;
			add_child(divider);


			folders->on_select = [this](FolderItem* item)
			{
				table->remove_elements();
				current_folder = item;
				current_folder->iterate_assets([this](AssetStorage::ptr e)
					{
						AssetItem::ptr elem(new AssetItem(e));
						table->add_child(elem);
					});
			};
			folders->init(AssetManager::get().get_folders().get());
		}


		void AssetExplorer::on_add_asset(AssetStorage* a)
		{
			if (current_folder == a->get_folder())
			{
				AssetItem::ptr elem(new AssetItem(a->get_ptr()));
				run_on_ui([this, elem]()
					{
						table->add_child(elem);
					}
				);
			}
		}

		void AssetExplorer::on_remove_asset(AssetStorage*)
		{
			//	AssetItem::ptr elem(new AssetItem(a));
			//	table->add_child(elem);
		}


		bool AssetItem::need_drag_drop()
		{
			return !asset->is_broken();
		}


		void GUI::Elements::AssetExplorer::draw(Context& c)
		{
			//	renderer->draw_container(get_ptr(), c);
		}
	}
}
