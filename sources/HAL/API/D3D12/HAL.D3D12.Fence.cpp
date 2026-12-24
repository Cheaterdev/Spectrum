module HAL:Fence;

import d3d12;
import windows;
import Core;

namespace HAL
{
    Event::Event()
    {
        fence_event = CreateEventExW(nullptr, nullptr, 0, Windows::EventAllAccess);
    }

    Event::~Event()
    {
        CloseHandle(fence_event);
    }

    void Event::wait()
    {
        PROFILE(L"Event wait");
        WaitForSingleObject(fence_event, Windows::WaitForever);
    }

    Fence::~Fence() {}

    Fence::Fence(Device& device)
    {
        device.native_device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&native_fence));
    }

    void Fence::signal(CounterType value)
    {
        native_fence->Signal(value);
    }

    Fence::CounterType Fence::get_completed_value() const
    {
        return native_fence->GetCompletedValue();
    }

    void Fence::wait(Fence::CounterType value) const
    {
        static thread_local Event e;
        //    uint64 compl = native_fence->GetCompletedValue();

        if (native_fence->GetCompletedValue() < value)
        {
            PROFILE(L"FenceWait");
            native_fence->SetEventOnCompletion(value, e.fence_event);
            e.wait();
        }
    }
}