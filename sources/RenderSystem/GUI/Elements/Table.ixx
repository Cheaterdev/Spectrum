export module GUI:Table;

import :Base;
import :ScrollContainer;
import :Image;
import :Label;
import :Resizer;


import :Button;

import :ComboBox;
export namespace GUI
{

    namespace Elements
    {


		class Table :public GUI::Elements::ScrollContainer
		{
			Base::ptr top_row;
			Base::ptr left_column;



		public:

			class Header :public Base
			{
				Table* table;
				Skin::StatusBar skin;
			public:
				using ptr = std::shared_ptr<Header>;
				//	Elements::Label::ptr header;
				Elements::Resizer::ptr dragger;

				void init_label(const std::string& name);

				void draw(Context& c) override;

				Header(const std::string& name, bool top, Table* table);

				virtual void on_bounds_changed(const rect& r) override;
			};




			std::vector<Header::ptr> columns;
			std::vector<Header::ptr> rows;
			std::vector<Base::ptr> cells;
			using ptr = std::shared_ptr<Table>;
			Base::ptr layer2;
			Base::ptr layer3;


			void recalculate();


			Table();

			void add_column(const std::string& name);

			uint add_row(std::string name);

			void set_cell(uint2 pos, Base::ptr elem);

			void init_test();

		};
    }
}