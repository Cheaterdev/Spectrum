export module Graphics:AssetExplorer;

import GUI;

import :Asset;
import :MeshAsset;

// Asks for the import settings in a window of `ui`.
export class UILoadingContext : public AssetLoadingContext
{
public:
	GUI::user_interface::ptr ui;
};

export namespace GUI
{
    namespace Elements
    {
        class asset_item: public base
        {
			image::ptr back_im;

                image::ptr im;
                label::ptr name;
				Texture back;
				Texture hover;

            public:
                using ptr = s_ptr<asset_item>;
                using wptr = w_ptr<asset_item>;
                asset_item(AssetStorage::ptr asset);

                AssetStorage::ptr asset;

                // Set by a higher layer (which can build a resource_preview window,
                // above the Graphics module) to open a preview for the given loaded
                // asset. asset_item only invokes it.
                static inline std::function<void(std::shared_ptr<Asset>)> on_open_preview;

                void draw(Context& c);

                virtual bool need_drag_drop() override;
                virtual bool on_mouse_action(mouse_action action, mouse_button button, vec2 pos) override;


        };


        class asset_explorer: public base, public AssetListener
        {
                //class renderer;
                //friend class renderer;
                status_bar::ptr stat_bar;
                container::ptr table;
                folder_item* current_folder = nullptr;
				void draw(Context& c);

            public:
                using ptr = s_ptr<asset_explorer>;
                using wptr = w_ptr<asset_explorer>;

                asset_explorer();

                virtual void on_add_asset(AssetStorage*) override;

                virtual void on_remove_asset(AssetStorage*) override;

        };
    }
}