export module HAL:API.RootSignature;

import :Utils;
import d3d12;

export namespace HAL
{
    namespace API
    {
        class RootSignature
        {
        protected:
            D3D::RootSignature root_signature;
        public:
            virtual ~RootSignature() = default;
            D3D::RootSignature get_native();
        };
    }
}