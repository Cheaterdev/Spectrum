module FrameGraph:UpscalerViewport;

import Core;

namespace FrameGraph
{
	namespace
	{
		id_generator<thread::lockable> g_ids;
	}

	UpscalerViewport::UpscalerViewport()
	{
		handle = uint32_t(g_ids.get());
	}

	UpscalerViewport::~UpscalerViewport()
	{
		g_ids.put(int(handle));
	}
}
