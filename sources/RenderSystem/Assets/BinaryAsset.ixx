export module Graphics:BinaryAsset;

import :Asset;
import :Texture;


export class BinaryAsset : public Asset
{
        std::string data;
        std::wstring file_name;
        resource_file_depender file_depends;

		std::shared_ptr<bool> tester;
        BinaryAsset();
    public:

        virtual ~BinaryAsset();
        using ptr = s_ptr<BinaryAsset>;
        using ref = AssetReference<BinaryAsset>;

        BinaryAsset(std::wstring file_name);

        std::string get_data();

        virtual Asset_Type get_type();
        virtual void update_preview(HAL::Texture::ptr preview);
        virtual void try_register();
		virtual void reload_resource() override;
    private:



        SERIALIZE_DECL();

};
// REGISTER_TYPE(AssetReference<BinaryAsset>);