module FrameGraph:UpscalerViewport;

import Core;

namespace FrameGraph
{
	namespace
	{
		id_generator<thread::lockable> ids;
	}

	UpscalerViewport::UpscalerViewport()
	{
		handle = uint32_t(ids.get());
	}

	UpscalerViewport::~UpscalerViewport()
	{
		ids.put(int(handle));
	}
}
