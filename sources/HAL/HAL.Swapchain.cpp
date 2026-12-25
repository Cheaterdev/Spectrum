module HAL:SwapChain;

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
