#pragma once

import Core;
import HAL;
import GUI;
import Graphics;

// Covers the window while the PSO sets outside PSOSets::UI() and PSOSets::Utility() are being built and GraphicsSystem
// is still starting, so it may only use widgets those two sets draw.
class LoadingScreen : public GUI::Base
{
	GUI::Elements::Label::ptr status;
	GUI::Elements::ProgressBar::ptr bar;
	bool shown = false;

public:
	using ptr = std::shared_ptr<LoadingScreen>;

	// window_controls: draw the title bar's buttons and drag area too.
	explicit LoadingScreen(bool window_controls);

	// Call once a frame. True when everything is loaded and the screen has been drawn at least once: what comes next
	// takes a moment to create, and the window would be empty until then.
	bool update(const EnginePSOHolder& psos, const GraphicsSystem& graphics);
};
