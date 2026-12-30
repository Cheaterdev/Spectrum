export module FrameGraph:ViewportContext;

import Core;
import HAL;
import Generated.Frame.Common;

export
{
	// Viewport dimensions set once per frame before graph setup.
	//
	// In the FrameGraph module, not Graphics, because the generated Passes modules call
	// get_context<Table::Frame::ViewportContext>() for [Size=ViewportContext::frame_size] and import only FrameGraph.
	// Where the specialization below is not visible the primary template silently wins, and they would get an
	// always-zeroed Table::Frame::ViewportContext instead of the ViewportInfo that Graphics fills in.
	struct ViewportInfo : Table::Frame::ViewportContext
	{
	};

	template<> struct context_type_for<Table::Frame::ViewportContext> { using type = ViewportInfo; };
}
