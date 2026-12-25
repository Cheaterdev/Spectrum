module NativeWindow;

import Core;
import HAL;
import GUI;

import <windows/windows_includes.h>;
import windows;

using GUI::NativeWindow;

void track_mouse(HWND hwnd)
{
    TRACKMOUSEEVENT tme;
    tme.cbSize = sizeof(TRACKMOUSEEVENT);
    tme.dwFlags = TME_LEAVE; //Type of events to track & trigger.
    tme.dwHoverTime = 0; //How long the mouse has to be in the window to trigger a hover event.
    tme.hwndTrack = hwnd;
    TrackMouseEvent(&tme);
}

namespace
{
    struct DwmMargins
    {
        int left, right, top, bottom;
    };

    // dwmapi is loaded by hand: the windows module doesn't pull in its header or import
    // library, and one function is all it takes.
    void extend_frame_into_client(HWND hwnd)
    {
        HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
        if (!dwm)
            return;

        using extend_fn = HRESULT(WINAPI*)(HWND, const DwmMargins*);
        if (auto extend = reinterpret_cast<extend_fn>(GetProcAddress(dwm, "DwmExtendFrameIntoClientArea")))
        {
            const DwmMargins margins = { 0, 0, 1, 0 };
            extend(hwnd, &margins);
        }

        // Windows 11: ask for the rounded corners explicitly (DWMWA_WINDOW_CORNER_PREFERENCE
        // = 33, DWMWCP_ROUND = 2); older versions don't know the attribute and ignore the call.
        using attribute_fn = HRESULT(WINAPI*)(HWND, DWORD, const void*, DWORD);
        if (auto set_attribute = reinterpret_cast<attribute_fn>(GetProcAddress(dwm, "DwmSetWindowAttribute")))
        {
            const int round = 2;
            set_attribute(hwnd, 33, &round, sizeof(round));
        }
    }

    // Blocks until DWM's next composition. Called while the user drags a window edge, after
    // the renderer has presented a frame for the new size, so the new window geometry and
    // that frame are composed together.
    void dwm_flush()
    {
        using flush_fn = HRESULT(WINAPI*)();
        static const auto flush = reinterpret_cast<flush_fn>(GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush"));
        if (flush)
            flush();
    }

    // GetDpiForWindow needs Windows 10 1607; 96 (100%) when it is not there.
    uint window_dpi(HWND hwnd)
    {
        using dpi_fn = uint(WINAPI*)(HWND);
        static const auto get_dpi = reinterpret_cast<dpi_fn>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"));
        return get_dpi ? get_dpi(hwnd) : 96;
    }

    // The application icon, drawn in code at the size asked for (a prism outline in the UI's
    // accent colour), so no resource file is needed. Straight alpha, three by three samples
    // per pixel for smooth edges. It lives as long as the process.
    HICON make_app_icon(int size)
    {
        std::vector<uint32_t> pixels(size_t(size) * size, 0);

        struct Point { float x, y; };
        const Point a = { 0.50f, 0.08f }, b = { 0.93f, 0.90f }, c = { 0.07f, 0.90f };
        const Point centre = { (a.x + b.x + c.x) / 3.0f, (a.y + b.y + c.y) / 3.0f };

        // Inside the triangle scaled about its centre by k (1 = the outline's outer edge).
        auto inside = [&](float px, float py, float k)
        {
            auto scaled = [&](Point p) { return Point{ centre.x + (p.x - centre.x) * k, centre.y + (p.y - centre.y) * k }; };
            const Point s0 = scaled(a), s1 = scaled(b), s2 = scaled(c);
            auto side = [](Point p, Point q, float x, float y) { return (q.x - p.x) * (y - p.y) - (q.y - p.y) * (x - p.x); };
            const float d0 = side(s0, s1, px, py), d1 = side(s1, s2, px, py), d2 = side(s2, s0, px, py);
            return (d0 >= 0 && d1 >= 0 && d2 >= 0) || (d0 <= 0 && d1 <= 0 && d2 <= 0);
        };

        for (int y = 0; y < size; y++)
            for (int x = 0; x < size; x++)
            {
                int covered = 0;
                for (int sy = 0; sy < 3; sy++)
                    for (int sx = 0; sx < 3; sx++)
                    {
                        const float px = (x + (sx + 0.5f) / 3.0f) / size;
                        const float py = (y + (sy + 0.5f) / 3.0f) / size;
                        if (inside(px, py, 1.0f) && !inside(px, py, 0.55f))
                            covered++;
                    }

                const uint32_t alpha = uint32_t(covered * 255 / 9);
                pixels[size_t(y) * size + x] = (alpha << 24) | (53u << 16) | (114u << 8) | 202u;   // BGRA: accent blue
            }

        std::vector<uint8_t> mask((size_t(size + 31) / 32 * 4) * size, 0);   // ignored: the colour bitmap has alpha
        ICONINFO info = {};
        info.fIcon    = true;
        info.hbmMask  = CreateBitmap(size, size, 1, 1, mask.data());
        info.hbmColor = CreateBitmap(size, size, 1, 32, pixels.data());
        HICON icon = CreateIconIndirect(&info);
        DeleteObject(info.hbmMask);
        DeleteObject(info.hbmColor);
        return icon;
    }

    bool is_window_button_hit(WPARAM hit)
    {
        return hit == HTMINBUTTON || hit == HTMAXBUTTON || hit == HTCLOSE;
    }
}

LRESULT CALLBACK window_proc(HWND hwnd, uint message, WPARAM wparam, LPARAM lparam)
{
    // Recover the pointer to our class, don't forget to type cast it back
    NativeWindow* window = reinterpret_cast<NativeWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    // Check if the pointer is NULL and call the Default WndProc
    if (window == NULL)
        return DefWindowProcW(hwnd, message, wparam, lparam);
    else
    {
        // Call the Message Handler for my class (handle_message)
        MSG msg;
        msg.hwnd = hwnd;
        msg.message = message;
        msg.wParam = wparam;
        msg.lParam = lparam;
        return window->handle_message(msg);
    }
}

void NativeWindow::create_window(int width, int height, LPCTSTR name)
{
    // The project builds as _MBCS, but the window is registered as Unicode
    // explicitly: an ANSI window gets WM_CHAR as code-page bytes, so anything
    // outside the active code page can't be typed.
    const std::wstring wname = convert(std::string_view(name));

    WNDCLASSEXW wc = { 0 };
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = (WNDPROC)window_proc;
    wc.cbClsExtra = NULL;
    wc.cbWndExtra = NULL;
    wc.hInstance = GetModuleHandle(NULL);
    wc.hIcon = NULL;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)COLOR_WINDOW;
    wc.lpszMenuName = NULL;
    wc.lpszClassName = wname.c_str();
    wc.hIconSm = NULL;
    RegisterClassExW(&wc);
    // Opens in the middle of the work area (the screen without the taskbar) of the monitor the
    // mouse is on, never partly off its top left corner; a window larger than the area is
    // shrunk to fit.
    POINT cursor = { 0, 0 };
    GetCursorPos(&cursor);
    MONITORINFO monitor = { sizeof(MONITORINFO) };
    int x = CW_USEDEFAULT, y = CW_USEDEFAULT;
    if (GetMonitorInfoW(MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY), &monitor))
    {
        const int area_width  = monitor.rcWork.right - monitor.rcWork.left;
        const int area_height = monitor.rcWork.bottom - monitor.rcWork.top;
        width  = std::min(width, area_width);
        height = std::min(height, area_height);
        x = monitor.rcWork.left + (area_width - width) / 2;
        y = monitor.rcWork.top + (area_height - height) / 2;
    }

    // WS_EX_NOREDIRECTIONBITMAP: no GDI surface behind the swapchain.
    HWND window = CreateWindowExW(WS_EX_WINDOWEDGE | WS_EX_NOREDIRECTIONBITMAP, wname.c_str(), wname.c_str(), WS_OVERLAPPEDWINDOW, x, y, width, height, NULL, NULL, GetModuleHandle(NULL), NULL);
    SetWindowLongPtrW(window, GWLP_USERDATA, (LONG_PTR)this);
    hwnd = window;

    // The taskbar and Alt+Tab icon.
    SendMessageW(window, WM_SETICON, ICON_BIG, (LPARAM)make_app_icon(GetSystemMetrics(SM_CXICON)));
    SendMessageW(window, WM_SETICON, ICON_SMALL, (LPARAM)make_app_icon(GetSystemMetrics(SM_CXSMICON)));

    if (custom_frame)
    {
        // Keeps the system shadow and rounded corners with the frame gone: a one pixel
        // frame extension is enough for DWM to keep drawing them.
        extend_frame_into_client(window);

        // Applies WM_NCCALCSIZE (client = the whole window) to the window just created.
        SetWindowPos(window, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    ShowWindow(window, SW_SHOWNORMAL);
    UpdateWindow(window);
}

NativeWindow::NativeWindow(ivec2 size, const std::string& name)
    : sizing(false), min_window_size{ 200, 100 }
{
    create_window(size.x, size.y, name.c_str());
}

NativeWindow::~NativeWindow()
{
    if (hwnd)
        on_destroy();
}

void NativeWindow::on_destroy()
{
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)0);
    ::DestroyWindow(hwnd);
    hwnd = 0;
}

void NativeWindow::on_size_begin()
{
	sizing = true;
}

void NativeWindow::on_size_end()
{
	sizing = false;
}

void NativeWindow::on_paint()
{
}
void  NativeWindow::on_resize(vec2 size)
{
}
LRESULT NativeWindow::handle_message(MSG msg)
{
    switch (msg.message)
    {
        case WM_SIZE:
            size = { GET_X_LPARAM(msg.lParam), GET_Y_LPARAM(msg.lParam) };
			on_resize(size);
            if (sizing)
                dwm_flush();
            break;
        case WM_MOUSEMOVE:
        {
            vec2 mouse_pos = { GET_X_LPARAM(msg.lParam), GET_Y_LPARAM(msg.lParam) };
			if (input_handler)input_handler->mouse_move_event(mouse_pos);
            track_mouse(hwnd);
            break;
        }

        case WM_MOUSELEAVE:
        {
            if (!GetCapture())
            {
                vec2 mouse_pos = { GET_X_LPARAM(msg.lParam), GET_Y_LPARAM(msg.lParam) };
				if (input_handler)input_handler->mouse_action_event(MouseAction::Cancel, MouseButton::Left, mouse_pos);
				if (input_handler)input_handler->mouse_action_event(MouseAction::Cancel, MouseButton::Right, mouse_pos);
				if (input_handler)input_handler->mouse_action_event(MouseAction::Cancel, MouseButton::Middle, mouse_pos);
            }

            //  return 0;
            break;
        }

        case WM_LBUTTONDOWN:
        {
            vec2 mouse_pos = { GET_X_LPARAM(msg.lParam), GET_Y_LPARAM(msg.lParam) };
			if (input_handler)input_handler->mouse_action_event(MouseAction::Down, MouseButton::Left, mouse_pos);
            break;
        }

        case WM_LBUTTONUP:
        {
            vec2 mouse_pos = { GET_X_LPARAM(msg.lParam), GET_Y_LPARAM(msg.lParam) };
			if (input_handler)input_handler->mouse_action_event(MouseAction::Up, MouseButton::Left, mouse_pos);
            break;
        }

        case WM_MBUTTONDOWN:
        {
            vec2 mouse_pos = { GET_X_LPARAM(msg.lParam), GET_Y_LPARAM(msg.lParam) };
			if (input_handler)input_handler->mouse_action_event(MouseAction::Down, MouseButton::Middle, mouse_pos);
            break;
        }

        case WM_MBUTTONUP:
        {
            vec2 mouse_pos = { GET_X_LPARAM(msg.lParam), GET_Y_LPARAM(msg.lParam) };
			if (input_handler)input_handler->mouse_action_event(MouseAction::Up, MouseButton::Middle, mouse_pos);
            break;
        }

        case WM_RBUTTONDOWN:
        {
            vec2 mouse_pos = { GET_X_LPARAM(msg.lParam), GET_Y_LPARAM(msg.lParam) };
			if (input_handler)input_handler->mouse_action_event(MouseAction::Down, MouseButton::Right, mouse_pos);
            break;
        }

        case WM_RBUTTONUP:
        {
            vec2 mouse_pos = { GET_X_LPARAM(msg.lParam), GET_Y_LPARAM(msg.lParam) };
			if (input_handler)input_handler->mouse_action_event(MouseAction::Up, MouseButton::Right, mouse_pos);
            break;
        }

        case WM_MOUSEWHEEL:
        {
            POINT pos = { GET_X_LPARAM(msg.lParam), GET_Y_LPARAM(msg.lParam) };
            ScreenToClient(hwnd, &pos);
			if (input_handler)input_handler->mouse_wheel_event(MouseWheel::Vertical, static_cast<float>(GET_WHEEL_DELTA_WPARAM(msg.wParam)) / WHEEL_DELTA, vec2(pos.x, pos.y));
            break;
        }

        case  WM_KEYDOWN:
        {
			if(input_handler)input_handler->key_action_event(KeyAction::Down, KeyCode(msg.wParam), current_key_mods());
            break;
        }

        case  WM_KEYUP:
        {
			if(input_handler)input_handler->key_action_event(KeyAction::Up, KeyCode(msg.wParam), current_key_mods());
            break;
        }

        case WM_CHAR:
        {
            const wchar_t unit = (wchar_t)msg.wParam;

            // Characters outside the BMP arrive as two WM_CHARs (surrogate pair).
            if (IS_HIGH_SURROGATE(unit))
            {
                high_surrogate = unit;
                break;
            }

            char32_t ch = unit;
            if (IS_LOW_SURROGATE(unit))
            {
                if (!high_surrogate)
                    break;
                ch = 0x10000 + ((char32_t(high_surrogate) - 0xD800) << 10) + (char32_t(unit) - 0xDC00);
            }
            high_surrogate = 0;

            if (input_handler)input_handler->char_event(ch);
            break;
        }

        case WM_ERASEBKGND:
        {
            //	  on_paint();
            return true;
        }

        case  WM_ENTERSIZEMOVE:
        {
            on_size_begin();
            break;
        }

        case  WM_EXITSIZEMOVE:
        {
            on_size_end();
            break;
        }

        case WM_PAINT:
            on_paint();
            break;

        case WM_CLOSE:
            on_destroy();
            return 0;

        case WM_SETCURSOR:
            // The default handler sets the class arrow on every mouse move, which then fights the
            // cursor the UI picks (the edit box beam flickered to an arrow). Own the client area.
            if (LOWORD(msg.lParam) == HTCLIENT && input_handler)
            {
                input_handler->apply_cursor();
                return 1;
            }
            return DefWindowProcW(msg.hwnd, msg.message, msg.wParam, msg.lParam);

        // Alt on its own arrives as a system key. It is the UI's (the ribbon's key tips), and
        // swallowing it also keeps Windows from opening the system menu on release. Alt with
        // another key (Alt+F4, Alt+Space) is left to the default handling.
        case WM_SYSKEYDOWN:
        case WM_SYSKEYUP:
            if (msg.wParam == VK_MENU && input_handler)
            {
                const bool repeat = msg.message == WM_SYSKEYDOWN && (msg.lParam & (1 << 30)) != 0;
                if (!repeat)
                    input_handler->key_action_event(msg.message == WM_SYSKEYDOWN ? KeyAction::Down : KeyAction::Up, KeyCode(msg.wParam), current_key_mods());
                return 0;
            }
            break;

        // Moved to a monitor with another scale: Windows suggests the window rectangle that
        // keeps it the same physical size; without taking it the window would jump in size.
        case WM_DPICHANGED:
        {
            const RECT* suggested = reinterpret_cast<const RECT*>(msg.lParam);
            SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                         suggested->right - suggested->left, suggested->bottom - suggested->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }

        case WM_NCCALCSIZE:
            if (custom_frame && msg.wParam)
            {
                // The client area is the whole window: no system title bar or borders.
                auto* params = reinterpret_cast<NCCALCSIZE_PARAMS*>(msg.lParam);

                if (IsZoomed(hwnd))
                {
                    // A maximised window overhangs the monitor by its invisible frame, whose
                    // size depends on the DPI of the monitor it is on. The work area of that
                    // monitor (the screen minus the taskbar) is what it should fill.
                    MONITORINFO info = { sizeof(MONITORINFO) };
                    if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &info))
                    {
                        RECT work = info.rcWork;

                        // An auto-hiding taskbar leaves the work area equal to the monitor, and a
                        // window covering every pixel would keep the taskbar from coming back:
                        // one pixel off the bottom (the usual place) leaves it a hot edge.
                        if (EqualRect(&info.rcWork, &info.rcMonitor))
                            work.bottom -= 1;

                        params->rgrc[0] = work;
                    }
                }

                return 0;
            }
            break;

        case WM_NCHITTEST:
            if (custom_frame)
            {
                POINT point = { GET_X_LPARAM(msg.lParam), GET_Y_LPARAM(msg.lParam) };
                ScreenToClient(hwnd, &point);

                RECT client;
                GetClientRect(hwnd, &client);

                // The resize borders are ours to report now; none while maximised.
                // 6 px at 100% (the system's own is about 8, which here would eat into the tab
                // bar's top row), scaled by the DPI of this window's monitor.
                const int border = IsZoomed(hwnd) ? 0 : std::max(4, MulDiv(6, int(window_dpi(hwnd)), 96));
                const bool at_left   = point.x < border;
                const bool at_right  = point.x >= client.right - border;
                const bool at_top    = point.y < border;
                const bool at_bottom = point.y >= client.bottom - border;

                if (at_top && at_left)     return HTTOPLEFT;
                if (at_top && at_right)    return HTTOPRIGHT;
                if (at_bottom && at_left)  return HTBOTTOMLEFT;
                if (at_bottom && at_right) return HTBOTTOMRIGHT;
                if (at_top)                return HTTOP;
                if (at_bottom)             return HTBOTTOM;
                if (at_left)               return HTLEFT;
                if (at_right)              return HTRIGHT;

                if (input_handler)
                {
                    switch (input_handler->hit_test_window(vec2(float(point.x), float(point.y))))
                    {
                        case WindowHit::Caption:  return HTCAPTION;
                        case WindowHit::Minimize: return HTMINBUTTON;
                        case WindowHit::Maximize: return HTMAXBUTTON;
                        case WindowHit::Close:    return HTCLOSE;
                        default: break;
                    }
                }

                return HTCLIENT;
            }
            break;

        // The window buttons are in the non-client area as far as Windows is concerned
        // (so Windows 11 shows its snap layouts over the maximise button), but the UI draws
        // and handles them: the pointer is forwarded as ordinary mouse events.
        // Over the caption and the resize borders too: no client mouse move arrives there, so
        // without this the last element hovered stays lit (the first tab, when the pointer
        // enters the title bar from the left).
        case WM_NCMOUSEMOVE:
            if (custom_frame && input_handler)
            {
                POINT point = { GET_X_LPARAM(msg.lParam), GET_Y_LPARAM(msg.lParam) };
                ScreenToClient(hwnd, &point);
                input_handler->mouse_move_event(vec2(float(point.x), float(point.y)));

                TRACKMOUSEEVENT track = { sizeof(TRACKMOUSEEVENT), TME_LEAVE | TME_NONCLIENT, hwnd, 0 };
                TrackMouseEvent(&track);
            }
            break;

        case WM_NCMOUSELEAVE:
            if (custom_frame && input_handler)
                input_handler->mouse_move_event(vec2(-10000.0f, -10000.0f));   // nothing is hovered any more
            break;

        case WM_NCLBUTTONDOWN:
        case WM_NCLBUTTONUP:
            if (custom_frame && input_handler && is_window_button_hit(msg.wParam))
            {
                POINT point = { GET_X_LPARAM(msg.lParam), GET_Y_LPARAM(msg.lParam) };
                ScreenToClient(hwnd, &point);
                input_handler->mouse_action_event(msg.message == WM_NCLBUTTONDOWN ? MouseAction::Down : MouseAction::Up,
                                                  MouseButton::Left, vec2(float(point.x), float(point.y)));
                return 0;
            }
            break;

        case WM_GETMINMAXINFO:
            LPMINMAXINFO max_info = (LPMINMAXINFO)msg.lParam;

            if (max_info)
                max_info->ptMinTrackSize = min_window_size;

            break;
    }

    return DefWindowProcW(msg.hwnd, msg.message, msg.wParam, msg.lParam);
}

void NativeWindow::minimize()
{
    PostMessageW(hwnd, WM_SYSCOMMAND, SC_MINIMIZE, 0);
}

void NativeWindow::toggle_maximize()
{
    PostMessageW(hwnd, WM_SYSCOMMAND, IsZoomed(hwnd) ? SC_RESTORE : SC_MAXIMIZE, 0);
}

void NativeWindow::request_close()
{
    PostMessageW(hwnd, WM_CLOSE, 0, 0);
}

bool NativeWindow::is_maximized() const
{
    return hwnd && IsZoomed(hwnd);
}

void NativeWindow::process_messages()
{
    MSG msg;

    // W variants: the A pump would convert WM_CHAR back to code-page bytes.
    while (PeekMessageW(&msg, NULL, 0U, 0U, PM_REMOVE) != 0)
    {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

std::wstring NativeWindow::get_clipboard_text() const
{
    std::wstring result;
    if (!OpenClipboard(hwnd))
        return result;

    if (HANDLE data = GetClipboardData(CF_UNICODETEXT))
    {
        if (auto text = static_cast<const wchar_t*>(GlobalLock(data)))
        {
            result = text;
            GlobalUnlock(data);
        }
    }

    CloseClipboard();
    return result;
}

void NativeWindow::set_clipboard_text(std::wstring_view text) const
{
    // Needs a real owner window: after OpenClipboard(nullptr), EmptyClipboard
    // leaves the clipboard ownerless and SetClipboardData fails.
    if (!OpenClipboard(hwnd))
        return;

    EmptyClipboard();

    const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    if (HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, bytes))
    {
        auto dst = static_cast<wchar_t*>(GlobalLock(mem));
        std::memcpy(dst, text.data(), text.size() * sizeof(wchar_t));
        dst[text.size()] = 0;
        GlobalUnlock(mem);

        if (!SetClipboardData(CF_UNICODETEXT, mem))
            GlobalFree(mem);
    }

    CloseClipboard();
}

KeyMods NativeWindow::current_key_mods()
{
    KeyMods mods;
    mods.shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    mods.ctrl  = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    mods.alt   = (GetKeyState(VK_MENU) & 0x8000) != 0;
    return mods;
}

void NativeWindow::redraw()
{
    if (!sizing)
        on_paint();
}

ivec2 NativeWindow::get_size() const
{
    return size;
}

std::vector<std::string> NativeWindow::file_open(const std::string& name, const std::string& start_path, const std::string& extension)
{
	std::vector<std::string> result;

	char files[256];
	char filter[512];
	{
		std::memset(filter, 0, sizeof(filter));
		std::memcpy(filter, extension.c_str(), std::min(extension.size(), 512_t));

		for (int i = 0; i < 512; i++)
		{
			if (filter[i] == '|')
				filter[i] = 0;
		}
	}
    OPENFILENAMEA opf = { 0 };
	opf.hwndOwner = 0;
	opf.lpstrFilter = filter;
	opf.lpstrCustomFilter = 0;
	opf.nMaxCustFilter = 0L;
	opf.nFilterIndex = 1L;
	opf.lpstrFile = files;
	opf.lpstrFile[0] = '\0';
	opf.nMaxFile = 256;
	opf.lpstrFileTitle = 0;
	opf.nMaxFileTitle = 50;
	opf.lpstrInitialDir = start_path.c_str();
	opf.lpstrTitle = name.c_str();
	opf.nFileOffset = 0;
	opf.nFileExtension = 0;
	opf.lpstrDefExt = "*.*";
	opf.lpfnHook = NULL;
	opf.lCustData = 0;
	opf.Flags = (OFN_NOCHANGEDIR | OFN_EXPLORER | OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_ALLOWMULTISELECT);//&~OFN_ALLOWMULTISELECT;
	opf.lStructSize = sizeof(OPENFILENAME);

	if (GetOpenFileNameA(&opf))
	{
		if (opf.nFileExtension)
		{
			result.push_back(opf.lpstrFile);
		}
		else
		{
			char* start = opf.lpstrFile;

			std::string dir = start;
			start += dir.size() + 1;
			dir += "\\";

			while (*start)
			{
				std::string file = start;
				start += file.size()+1;
				result.push_back(dir+file);
			}
		}

}
	return result;
}