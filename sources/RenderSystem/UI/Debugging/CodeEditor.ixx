export module GUI:Debug.CodeEditor;

import stl.core;
import :DockBase;

export namespace GUI
{
	namespace Elements
	{
		namespace Debug
		{
			// Opens a source file as a page of `docker`: syntax colors, compile errors pinned to the text, plus
			// Ctrl+B / Ctrl+I and right-click > Color for formatting. Line and column are 1-based, 0 = don't move the caret.
			void open_code_editor(DockBase& docker, std::string file_name, int line, int column);
		}
	}
}
