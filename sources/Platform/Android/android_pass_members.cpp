module FrameGraph;
import HAL;
import Generated.Frame.Common;
import Generated.Dev.Passes;
import Generated.Renderer.Passes;

using namespace FrameGraph;

// Dev::Profiler's render() sits in PassDefaults.cpp, which the Android build does not compile; the
// passes of UIPipeline need it to link. It draws nothing there either.
extern "C++" void PassDefault<Passes::Dev::Profiler>::render(Passes::Dev::Profiler::Context&, FrameGraph::FrameContext&) {}

// ResultCreation creates ResultTexture (its setup is generated) and clears it, as in PassDefaults.cpp.
extern "C++" void PassDefault<Passes::Renderer::ResultCreation>::render(Passes::Renderer::ResultCreation::Context& data, FrameGraph::FrameContext& context)
{
	RT::Frame::SingleColor rt;
	rt.GetColor() = data.ResultTexture->render_target;
	context.get_list()->get_graphics().set_rtv(rt, HAL::RTOptions::Default | HAL::RTOptions::ClearColor);
}
