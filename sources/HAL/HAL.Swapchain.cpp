module HAL:SwapChain;
import :Queue;
import :Device;



namespace HAL
{

	FenceWaiter SwapChain::get_fence()
	{
		return frames[frame_index].fence_event;
	}
	void SwapChain::wait_for_free()
	{

		PROFILE(L"wait_for_free");
		frames[frame_index].fence_event.wait();

			//if(GetAsyncKeyState('0'))
			//{
			//
			//						HAL::Device::get().get_queue(HAL::CommandListType::DIRECT)->signal_and_wait();
			//	HAL::Device::get().get_queue(HAL::CommandListType::COMPUTE)->signal_and_wait();
			//	HAL::Device::get().get_queue(HAL::CommandListType::COPY)->signal_and_wait();
			//
			//}
//for(auto &f:frames)
//{
//f.fence_event.wait();
//}
	}

	const TextureResource::ptr& SwapChain::get_current_frame()
	{
		return frames[frame_index].render_target;
	}

	const TextureResource::ptr& SwapChain::get_prev_frame()
	{
		int id = frame_index - 1;
		if (id == -1)id = static_cast<int>(frames.size() - 1);
		return frames[id].render_target;
	}

}