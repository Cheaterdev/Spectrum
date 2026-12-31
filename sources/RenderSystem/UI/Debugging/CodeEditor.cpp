module GUI:Debug.CodeEditor;

import :Button;
import :EditText;
import :Label;
import :SyntaxHighlight;
import TextEngine;
import HAL;

void GUI::Elements::Debug::open_code_editor(GUI::Elements::DockBase& docker, std::string file_name, int line, int column)
{
	GUI::Base::ptr page(new GUI::Base());
	page->docking = GUI::Dock::Fill;
	page->padding = { 10, 10, 10, 10 };

	auto hint = std::make_shared<GUI::Elements::Label>();
	hint->docking = GUI::Dock::Top;
	hint->text = "Enter, Tab, wheel to scroll. Select text: Ctrl+B / Ctrl+I, right-click > Color. Drag selected text to move it.";
	hint->margin = { 0, 0, 0, 8 };
	page->add_child(hint);

	auto code = std::make_shared<GUI::Elements::EditText>(Text::Style{ 14, Text::Weight::Normal, Text::Family::Mono });
	code->multiline = true;
	code->line_numbers = true;

	const std::string extension = std::filesystem::path(file_name).extension().string();
	if (extension == ".hlsl" || extension == ".hlsli" || extension == ".h")
		code->highlighter = GUI::Syntax::highlight_hlsl;

	std::ifstream file(FileSystem::get().disk_path(file_name));
	std::stringstream source;
	source << file.rdbuf();
	code->set_text(file ? source.str() : "// " + file_name + " not found\n");

	// Compile the buffer exactly as the engine compiles this pixel
	// shader, and pin DXC's messages to the text.
	// Fixed sizes, like the viewport toolbar: a MATCH_CHILDREN row
	// of LEFT-docked children measures to zero height.
	GUI::Base::ptr toolbar(new GUI::Base());
	toolbar->docking = GUI::Dock::Top;
	toolbar->height_size = GUI::SizeType::Fixed;
	toolbar->size = { 0, 26 };
	toolbar->margin = { 0, 0, 0, 6 };

	auto compile = std::make_shared<GUI::Elements::Button>();
	compile->get_label()->text = "Compile";
	compile->docking = GUI::Dock::Left;
	compile->width_size = GUI::SizeType::Fixed;
	compile->size = { 90, 26 };
	toolbar->add_child(compile);

	auto status = std::make_shared<GUI::Elements::Label>();
	status->docking = GUI::Dock::Fill;
	status->magnet_text = FW1_LEFT | FW1_VCENTER;
	status->margin = { 10, 0, 0, 0 };
	status->text = "Press Compile to check the shader";
	toolbar->add_child(status);

	GUI::Elements::EditText::wptr code_weak = code;
	GUI::Elements::Label::wptr status_weak = status;
	compile->on_click = [code_weak, status_weak, file_name](GUI::Elements::Button::ptr)
		{
			auto code = code_weak.lock();
			if (!code) return;

			std::string errors;
			auto result = HAL::ShaderCompiler::get().compile_shader(code->get_text(), { HAL::ShaderMacro("BUILD_FUNC_PS") },
				"ps_6_8", "PS", HAL::ShaderOptions::None, nullptr, file_name, &errors);

			// DXC (clang-style): "file:line:col: error: message"; the lines in
			// between (source excerpt, caret) don't match and are skipped.
			const std::string short_name = std::filesystem::path(file_name).filename().string();

			std::vector<Text::Diagnostic> diagnostics;
			std::istringstream lines(errors);
			for (std::string line; std::getline(lines, line); )
			{
				if (!line.empty() && line.back() == '\r') line.pop_back();

				Text::Diagnostic d;
				size_t severity = std::string::npos, text_at = 0;
				for (auto [tag, warning] : { std::pair{ ": fatal error: ", false }, std::pair{ ": error: ", false }, std::pair{ ": warning: ", true } })
					if ((severity = line.find(tag)) != std::string::npos)
					{
						d.warning = warning;
						text_at   = severity + std::strlen(tag);
						break;
					}
				if (severity == std::string::npos) continue;

				// "file:line:col" -- split from the right, the path may hold ':'.
				const std::string location = line.substr(0, severity);
				const size_t col_sep  = location.rfind(':');
				const size_t line_sep = col_sep == std::string::npos ? std::string::npos : location.rfind(':', col_sep - 1);
				if (line_sep == std::string::npos) continue;

				const std::string where = location.substr(0, line_sep);
				const int line_no = std::atoi(location.c_str() + line_sep + 1);
				const int col_no  = std::atoi(location.c_str() + col_sep + 1);
				d.message = line.substr(text_at);

				// Errors inside included files are pinned to the first line.
				if (std::filesystem::path(where).filename().string() == short_name)
				{
					d.line   = std::max(0, line_no - 1);
					d.column = std::max(0, col_no - 1);
				}
				else
					d.message = where + ":" + std::to_string(line_no) + ": " + d.message;

				diagnostics.push_back(std::move(d));
			}

			const size_t error_count = std::count_if(diagnostics.begin(), diagnostics.end(), [](auto& d) { return !d.warning; });
			if (auto s = status_weak.lock())
				s->text = result ? "Compiled OK" + (diagnostics.empty() ? std::string() : " (" + std::to_string(diagnostics.size()) + " warnings)")
								 : std::to_string(error_count) + " error(s), hover the red marks for details";

			code->set_diagnostics(std::move(diagnostics));
		};

	page->add_child(toolbar);

	code->docking = GUI::Dock::Fill;
	page->add_child(code);

	if (line > 0)
		code->goto_line(uint32_t(line - 1), uint32_t(std::max(column - 1, 0)));

	docker.get_tabs()->add_page(std::filesystem::path(file_name).filename().string(), page);
}
