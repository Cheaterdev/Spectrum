#include "LoadingScreen.h"

using namespace GUI;
using namespace GUI::Elements;

LoadingScreen::LoadingScreen(bool window_controls)
{
	docking = Dock::Fill;

	// The ribbon, which is the title bar otherwise, is not there yet.
	if (window_controls)
	{
		constexpr float height = 28.0f;

		auto caption = std::make_shared<Base>();
		caption->docking = Dock::Top;
		caption->size = { 0, height };
		caption->window_region = WindowHit::Caption;
		for (auto command : { WindowCommand::Close, WindowCommand::MaximizeRestore, WindowCommand::Minimize })
			caption->add_child(std::make_shared<RibbonCaptionButton>(command, 46.0f, height));
		add_child(caption);
	}

	auto area = std::make_shared<Base>();
	area->docking = Dock::Fill;
	add_child(area);

	auto panel = std::make_shared<Base>();
	panel->docking = Dock::Fill;
	panel->width_size = SizeType::Fixed;
	panel->height_size = SizeType::Fixed;
	panel->size = { 360, 72 };
	panel->x_type = PosXType::Center;
	panel->y_type = PosYType::Center;
	area->add_child(panel);

	auto add_label = [&](float font_size)
	{
		auto label = std::make_shared<Label>();
		label->docking = Dock::Top;
		label->magnet_text = FW1_CENTER | FW1_VCENTER;
		label->font_size = font_size;
		panel->add_child(label);
		return label;
	};

	add_label(FontSizes::big)->text = "Spectrum";

	bar = std::make_shared<ProgressBar>();
	bar->margin = { 0, 10, 0, 10 };
	panel->add_child(bar);

	status = add_label(FontSizes::regular);
}

bool LoadingScreen::update(const EnginePSOHolder& psos, const GraphicsSystem& graphics)
{
	const auto pipelines = psos.progress();
	const auto assets = graphics.startup_progress();
	const uint finished = pipelines.finished + assets.finished;
	const uint total = pipelines.total + assets.total;

	const auto count = [](const auto& progress)
	{
		return std::to_string(progress.finished) + " / " + std::to_string(progress.total);
	};
	bar->value = float(finished) / total;
	status->text = "Pipelines: " + count(pipelines) + "    Assets: " + count(assets);

	return std::exchange(shown, true) && finished == total;
}
