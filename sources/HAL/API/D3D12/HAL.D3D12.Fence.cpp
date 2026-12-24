module HAL:Fence;

import d3d12;
import windows;
import Core;

#undef THIS
namespace HAL
{
    Event::Event()
    {
        m_fenceEvent = CreateEventExW(nullptr, nullptr, 0, Windows::EventAllAccess);
    }

    Event::~Event()
    {
        CloseHandle(m_fenceEvent);
    }

    void Event::wait()
    {
        PROFILE(L"Event wait");
        WaitForSingleObject(m_fenceEvent, Windows::WaitForever);
    }

    Fence::~Fence() {}

    Fence::Fence(Device& device)
    {
        device.native_device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&m_fence));
    }

    void Fence::signal(CounterType value)
    {
        m_fence->Signal(value);
    }

    Fence::CounterType Fence::get_completed_value() const
    {
        return m_fence->GetCompletedValue();
    }

    void Fence::wait(Fence::CounterType value) const
    {
        static thread_local Event e;
        //    uint64 compl = m_fence->GetCompletedValue();

        if (m_fence->GetCompletedValue() < value)
        {
            PROFILE(L"FenceWait");
            m_fence->SetEventOnCompletion(value, e.m_fenceEvent);
            e.wait();
        }
    }
}