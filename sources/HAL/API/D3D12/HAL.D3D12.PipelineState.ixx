export module HAL:API.PipelineState;

import :Types;
import d3d12;
import wrl;
import Core;

export namespace HAL {

    namespace API {

        class TrackedPipeline : public tracked_object
        {
        public:
            ComPtr<ID3D12PipelineState> pipeline_state;
            ComPtr<ID3D12StateObject>   state_object;

            ComPtr<ID3D12PipelineState> get_native();
            ComPtr<ID3D12StateObject>   get_native_state();

            bool is_built() const { return pipeline_state || state_object; }
        };

        class PipelineStateBase
        {
        public:
            virtual ~PipelineStateBase() = default;

            std::string get_cache();

            ComPtr<ID3D12PipelineState> get_native();
            ComPtr<ID3D12StateObject>   get_native_state();
        };

        class StateObject
        {
        protected:
            ComPtr<ID3D12StateObjectProperties1> state_object_properties;
        };
    }
}