export module Graphics:UpscalingDLSS;

import HAL;
// For is_rtx_supported() in upscaler_is_available() -- RenderSystem is a
// standalone module (imports only HAL/Core), so no partition cycle.
import RenderSystem;
import Core;
import Generated.Post.Upscale.Common;

export
{
	// Set once Streamline has started, which in the app is seconds after the first frames. Nothing may call
	// Nvidia::Streamline / DLSS / DLSSRR ::get() before: it would block on the start, and DLSS would look up its entry
	// points too early and stay unavailable.
	std::atomic<bool> dlss_started = false;

	bool dlss_is_available() { return dlss_started && Nvidia::DLSS::get().available(); }

	// Single source of truth for the DLSS quality mode this pipeline uses —
	// read by both UpscalingDLSS.cpp's upscale() call and main.cpp's frame_size
	// query. Mutable so main.cpp's DLSS-quality combobox can change it at runtime.
	Nvidia::DLSSMode upscaling_dlss_mode = Nvidia::DLSSMode::MaxPerformance;

	// User override for render scale, as a percent between
	// DLSSOptimalSettings::render_size_min and render_size_max. -1 means
	// "use DLSS's own recommended render_size" (the default); set by
	// main.cpp's scale slider/"Recommended" button.
	float upscaling_dlss_scale_override = -1.0f;

	// False when main.cpp's "downsampled" toggle is off — frame_size ==
	// upscale_size that frame, so there is nothing to upscale. UpscalingDLSS
	// and FSR both gate on this (in addition to their existing DLSS-
	// availability check) so neither runs a pointless native-to-native
	// upscale; SMAA gates on the opposite so native rendering still gets AA.
	bool upscaling_enabled = true;

	// Post::Upscale::UpscalerType itself is SIG-declared now (UpscalingDLSS.prism), so it's
	// visible via plain `import HAL;` -- needed by the generated Passes .cpp,
	// a dedicated TU generated [SetupCondition]/[RenderCondition] bodies
	// compile in (that of the pass's namespace).

	// Is `type` runnable at all on this hardware/SDK? FSR has no gate, so it
	// is always valid -- which makes it both the default and the fallback.
	//
	// DLSS-RR folds in rtx_supported deliberately: ray reconstruction
	// reconstructs from ray-traced inputs, so on a non-RTX device there is
	// nothing for it to reconstruct. Answering "unavailable" here is what
	// lets every RR-gated pass test the selection alone (`upscaler_type ==
	// DLSSRR`) instead of re-ANDing rtx_supported && dlssrr_available at each
	// site -- see set_upscaler_type()'s invariant below.
	bool upscaler_is_available(Post::Upscale::UpscalerType type)
	{
		switch (type)
		{
		case Post::Upscale::UpscalerType::DLSS:   return dlss_is_available();
		case Post::Upscale::UpscalerType::DLSSRR: return dlss_started && RenderSystem::get().get_device().is_rtx_supported() &&
										  Nvidia::DLSSRR::get().available();
		case Post::Upscale::UpscalerType::FSR:
		default:                   return true;
		}
	}
}

namespace UpscalerDetail
{
	Post::Upscale::UpscalerType selected_upscaler = Post::Upscale::UpscalerType::FSR;
}

export
{
	// Explicit user choice among the upscalers, when upscaling_enabled is
	// on -- replaces the old implicit hardware-priority chain (DLSS-RR >
	// DLSS-SR > FSR) with a direct switch, set by main.cpp's upscaler
	// combobox.
	//
	// INVARIANT: only ever holds a type upscaler_is_available() accepts.
	// Every reader may therefore test the selection ALONE -- `upscaler_type ==
	// DLSSRR` already implies dlssrr_available && rtx_supported, and
	// `!= DLSSRR` already covers "RR was asked for but can't run". That is
	// what keeps the generated [SetupCondition] expressions (FSR.prism,
	// UpscalingDLSS*.prism, voxel.prism, nrd_sig_test.prism) down to one context
	// read instead of three, and it is why this is a read-only reference:
	// assigning to it is a compile error, so the clamp in set_upscaler_type()
	// cannot be bypassed by a new write site.
	const Post::Upscale::UpscalerType& upscaler_type = UpscalerDetail::selected_upscaler;

	// The one mutation point. An unavailable request falls back to FSR rather
	// than being stored and re-checked downstream.
	void set_upscaler_type(Post::Upscale::UpscalerType type)
	{
		UpscalerDetail::selected_upscaler = upscaler_is_available(type) ? type : Post::Upscale::UpscalerType::FSR;
	}
}
