export module HAL:API.Fence;
import :Utils;

export namespace HAL
{
    namespace API
    {
        class Fence
        {
        public:
            D3D::Fence    native_fence;
            using CounterType = uint64;
        };

        class Event
        {
            friend class Fence;
        public:
            HANDLE fence_event;
        };

    }
}