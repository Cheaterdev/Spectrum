module GUI:Table;

import :Renderer;

namespace GUI
{
    namespace Elements
    {

        void Table::Header::init_label(const std::string& name)
        {
            auto lbl = std::make_shared<Elements::Label>();
            lbl->docking = Dock::Fill;
            lbl->text = name;
            add_child(lbl);
        }

        void Table::Header::draw(Context& c)
        {
            c.renderer->draw_color(c, float4(53, 114, 202, 255) / 255.0f, get_render_bounds());
        }

        Table::Header::Header(const std::string& name, bool top, Table* table) : table(table)
        {
            skin = Skin::get().default_status_bar;
            init_label(name);
            if (top)
            {
                docking = Dock::Left;
                width_size = SizeType::Fixed;
                height_size = SizeType::Fixed;
                minimal_size.x = 100;
                size = { 32,28 };
                y_type = PosYType::Top;
            }
            else
            {
                docking = Dock::Top;
                height_size = SizeType::Fixed;
                width_size = SizeType::Fixed;

                size = { 32,28 };
                x_type = PosXType::Left;
            }
            minimal_size.y = 28;
            padding = { 4,4,4,4 };
            draw_helper = true;

            dragger.reset(new Elements::Resizer());
            if (top)
            {
                dragger->docking = Dock::Left;
                dragger->height_size = SizeType::MatchParent;
                dragger->dir = Elements::Direction::Right;
                dragger->y_type = PosYType::Top;
            }
            else
            {
                dragger->docking = Dock::Top;
                dragger->width_size = SizeType::MatchParent;
                dragger->dir = Elements::Direction::Bottom;
                dragger->x_type = PosXType::Left;
            }

            dragger->target = this;
        }

        void Table::Header::on_bounds_changed(const rect& r)
        {
            Base::on_bounds_changed(r);
            table->recalculate();
        }

        void Table::recalculate()
        {
            auto top_left = columns.front()->get_render_bounds();
            auto left_top = rows.front()->get_render_bounds();

            for (auto&& c : rows)
                c->size = { top_left.w, c->size.get().y };

            for (auto&& c : columns)
                c->size = { c->size.get().x,left_top.h };

            for (uint i = 0; i < rows.size() - 1; i++)
            {
                for (uint j = 0; j < columns.size() - 1; j++)
                {
                    auto cell = cells[j + i * (columns.size() - 1)];
                    if (cell)
                    {
                        cell->pos = float2{ columns[j + 1]->get_render_bounds().x, rows[i + 1]->get_render_bounds().y } - contents->get_render_bounds().pos;
                        cell->size = float2{ columns[j + 1]->get_render_bounds().w, rows[i + 1]->get_render_bounds().h };
                    }

                }
            }
        }

        Table::Table()
        {
            Base::ptr layer1 = std::make_shared<Base>();
            layer1->docking = Dock::Fill;
            layer1->clickable = false;
            add_child(layer1);


            layer2 = std::make_shared<Base>();
            layer2->docking = Dock::None;
            layer2->size = { 0,0 };
            layer2->width_size = SizeType::MatchParent;
            layer2->height_size = SizeType::MatchChildren;
            layer2->clickable = false;
            add_child(layer2);

            layer3 = std::make_shared<Base>();
            layer3->docking = Dock::None;
            layer3->size = { 0,0 };
            layer3->width_size = SizeType::MatchChildren;
            layer3->height_size = SizeType::MatchParent;
            layer3->clickable = false;
            layer3->debug = true;
            add_child(layer3);

            // get rid of this
            add_row("");
            add_column("");
            cells.resize(0);
        }

        void Table::add_column(const std::string& name)
        {
               cells.resize(cells.size() + rows.size(), nullptr);
            columns.emplace_back(std::make_shared<Header>(name, true, this));
            layer3->add_child(columns.back());
            layer3->add_child(columns.back()->dragger);
        }

        uint Table::add_row(std::string name)
        {
            cells.resize(cells.size() + columns.size(), nullptr);
            rows.emplace_back(std::make_shared<Header>(name, false, this));
            layer2->add_child(rows.back());
            layer2->add_child(rows.back()->dragger);

            return uint(rows.size()) - 1;
        }

        void Table::set_cell(uint2 pos, Base::ptr elem)
        {
            cells[pos.x + pos.y * (columns.size() - 1)] = (elem);
            contents->add_child(elem);
        }

        void Table::init_test()
        {
            ::Table::Frame::Camera cam;

            add_column("Name");
            add_column("Time");
            add_column("Count");

            for (uint i = 0;i < 20;i++)
            {
                add_row(std::to_string(i));

                for (uint j = 0;j < 3;j++)
                {
                    uint r = std::rand() % 3;

                    if (r == 0) {
                        auto label = std::make_shared<Elements::Label>();
                        label->text = std::to_string(i) + "_" + std::to_string(j);
                        set_cell(uint2(j, i), label);
                    }
                    if (r == 1) {
                        auto button = std::make_shared<Elements::Button>();
                        button->get_label()->text = std::to_string(i) + "_" + std::to_string(j);
                        set_cell(uint2(j, i), button);
                    }

                    if (r == 2) {
                        auto combo_box = std::make_shared<Elements::ComboBox>();
                        combo_box->get_label()->text = std::to_string(i) + "_" + std::to_string(j);

                        combo_box->add_item("1");
                        combo_box->add_item("2");
                        combo_box->add_item("3");

                        set_cell(uint2(j, i), combo_box);
                    }
                }

            }
        }

    }
}

