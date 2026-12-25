export module NativeWindow;

import Core;
import HAL;
import GUI;

import <windows/windows_includes.h>;
import windows;

export namespace GUI
{
	// The Win32 window a UserInterface lives in: turns its messages into InputHandler events.
	class NativeWindow : public HAL::WindowProvider
	{
		HWND hwnd;
		wchar_t high_surrogate = 0;

		void create_window(int width, int height, LPCTSTR name);
		// The window draws its own title bar: the client area covers the whole window, the UI says
		// where the caption, the resize borders and the minimise / maximise / close buttons are
		// (InputHandler::hit_test_window), and Windows keeps the shadow, snapping and animations.
		bool custom_frame = true;
		static KeyMods current_key_mods();
	protected:
		explicit NativeWindow(ivec2 size = { 1024, 768 }, const std::string& name = "Spectrum");
		~NativeWindow();
		/** Window events */

		std::atomic<bool> sizing;
		POINT min_window_size;
		ivec2 size;

		virtual	void on_size_begin();
		virtual	void on_size_end();
		virtual void on_destroy();
		virtual	void on_paint();
		virtual	void on_resize(vec2 new_size);

		InputHandler* input_handler = nullptr;
	public:
		void redraw();
		ivec2 get_size() const;
		HWND get_hwnd() const { return hwnd; }
		void* get_native_window() const override { return hwnd; }
		virtual LRESULT handle_message(MSG msg);

		static void process_messages();

		// Window commands for the UI's own title bar buttons. Posted, so they are safe from the UI thread.
		bool has_custom_frame() const { return custom_frame; }
		void minimize();
		void toggle_maximize();
		void request_close();
		bool is_maximized() const;

		std::wstring get_clipboard_text() const;
		void set_clipboard_text(std::wstring_view text) const;


		static std::vector<std::string> file_open(const std::string& name, const std::string& start_path, const std::string& extension);
	};
}
