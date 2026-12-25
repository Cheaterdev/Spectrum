// DLSS Ray Reconstruction's FrameGraph pass. No new exports of its own —
// PassDefault<Passes::Post::Upscale::UpscalingDLSSRR>::setup/render (UpscalingDLSSRR.cpp)
// reuse UpscalingDLSS.cpp's globals (upscaling_enabled, upscaling_dlss_mode).
export module Graphics:UpscalingDLSSRR;

import HAL;
import :UpscalingDLSS;
