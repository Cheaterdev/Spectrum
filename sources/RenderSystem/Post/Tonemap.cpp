module Graphics:Tonemap;

import HAL;
import Core;
import Generated.Post.Common;

using namespace FrameGraph;
using namespace HAL;

namespace
{
	VariableContext& tonemap_context()
	{
		static auto ctx = VariableContext::create(L"Tonemap");
		return *ctx;
	}

	Variable<bool>            enabled        = { true, "Enabled", &tonemap_context() };
	Variable<Post::TonemapOperator> tonemap_curve       = { Post::TonemapOperator::AgX, "Operator", &tonemap_context() };
	Variable<bool>            auto_exposure  = { true, "Auto exposure", &tonemap_context() };
	Variable<float>           compensation   = { 0.0f, "Exposure compensation (EV)", &tonemap_context(), -6.0f, 6.0f };
	Variable<float>           manual_ev      = { 0.0f, "Manual EV", &tonemap_context(), -10.0f, 16.0f };
	Variable<float>           speed_up       = { 3.0f, "Adapt speed brighten", &tonemap_context(), 0.1f, 20.0f };
	Variable<float>           speed_down     = { 1.0f, "Adapt speed darken", &tonemap_context(), 0.1f, 20.0f };
	Variable<float>           low_percent    = { 0.5f, "Metering low percentile", &tonemap_context(), 0.0f, 0.99f };
	Variable<float>           high_percent   = { 0.95f, "Metering high percentile", &tonemap_context(), 0.01f, 1.0f };
	Variable<float>           min_ev         = { -10.0f, "Min scene EV", &tonemap_context(), -16.0f, 16.0f };
	Variable<float>           max_ev         = { 12.0f, "Max scene EV", &tonemap_context(), -16.0f, 20.0f };

	// HDR output only applies when the window's display is in HDR mode.
	Variable<bool>            hdr_output     = { true, "HDR output", &tonemap_context() };
	// Where the scene's diffuse white lands; 203 nits is the BT.2408 reference.
	Variable<float>           paper_white    = { 203.0f, "HDR paper white (nits)", &tonemap_context(), 80.0f, 600.0f };
	// 0 = the display's reported peak.
	Variable<float>           peak_override  = { 0.0f, "HDR peak override (nits)", &tonemap_context(), 0.0f, 4000.0f };

	bool reset_pending = true;
	bool prev_auto_exposure = true;
}

void tonemap_update_selectors(FrameGraph::Graph& graph)
{
	graph.get_context<Table::Post::TonemapSelectors>().enabled = enabled;

	if (auto_exposure && !prev_auto_exposure)
		reset_pending = true;
	prev_auto_exposure = auto_exposure;
}

TonemapSettings tonemap_settings()
{
	return {
		.tonemap_operator   = int(Post::TonemapOperator(tonemap_curve)),
		.auto_exposure      = auto_exposure,
		.compensation       = compensation,
		.manual_ev          = manual_ev,
		.speed_up           = speed_up,
		.speed_down         = speed_down,
		.low_percent        = low_percent,
		.high_percent       = high_percent,
		.min_ev             = min_ev,
		.max_ev             = max_ev,
		.hdr_output         = hdr_output,
		.paper_white_nits   = paper_white,
		.peak_override_nits = peak_override,
	};
}

bool tonemap_take_reset()
{
	const bool reset = reset_pending;
	reset_pending = false;
	return reset;
}
