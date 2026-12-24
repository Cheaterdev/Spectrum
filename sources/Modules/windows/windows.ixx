export module windows;
export import "windows_includes.h";

// SDK macros do not cross a module boundary, so the ones the engine uses are C++ entities here, with the macro as
// the value. Platform/Android/shims/windows.ixx has the same names for Android.

export enum class ConsoleColor : WORD
{
	Blue      = FOREGROUND_BLUE,
	Green     = FOREGROUND_GREEN,
	Red       = FOREGROUND_RED,
	Yellow    = FOREGROUND_RED | FOREGROUND_GREEN,
	White     = FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE,
	Intensity = FOREGROUND_INTENSITY,
};
export void enum_flags(ConsoleColor);   // see Core/Utils/Enums.ixx

export enum class CodePage : UINT
{
	Ansi = CP_ACP,
	Utf8 = CP_UTF8,
};

// Letters and digits are their ASCII codes: KeyCode('A').
export enum class KeyCode : int
{
	MousePress = -1,   // not a key: how the GUI's key hooks are told about one
	None       = 0,
	Back       = VK_BACK,
	Tab        = VK_TAB,
	Return     = VK_RETURN,
	Shift      = VK_SHIFT,
	Control    = VK_CONTROL,
	Alt        = VK_MENU,
	Escape     = VK_ESCAPE,
	Space      = VK_SPACE,
	PageUp     = VK_PRIOR,
	PageDown   = VK_NEXT,
	End        = VK_END,
	Home       = VK_HOME,
	Left       = VK_LEFT,
	Up         = VK_UP,
	Right      = VK_RIGHT,
	Down       = VK_DOWN,
	Insert     = VK_INSERT,
	Delete     = VK_DELETE,
	F1         = VK_F1,
	F5         = VK_F5,
	F12        = VK_F12,
};

export namespace Windows
{
	inline HANDLE const InvalidHandle = INVALID_HANDLE_VALUE;   // a pointer cast, so not constexpr
	inline constexpr DWORD StdInput  = STD_INPUT_HANDLE;
	inline constexpr DWORD StdOutput = STD_OUTPUT_HANDLE;

	inline constexpr DWORD WaitForever    = INFINITE;
	inline constexpr DWORD EventAllAccess = EVENT_ALL_ACCESS;

	inline constexpr DWORD  MaxPath                   = MAX_PATH;
	inline constexpr DWORD  LoadWithAlteredSearchPath = LOAD_WITH_ALTERED_SEARCH_PATH;
	inline constexpr UINT32 OnlyActiveDisplayPaths    = QDC_ONLY_ACTIVE_PATHS;
}

// ---- Dialogs, keyboard, threads ----------------------------------------------
export void show_error(const char* text)
{
	MessageBoxA(nullptr, text, "Error!", MB_OK);
}

export bool ask_yes_no(const char* text, const char* caption)
{
	return MessageBoxA(nullptr, text, caption, MB_YESNO) == IDYES;
}

// The state right now, from any thread.
export bool is_key_down(KeyCode key)
{
	return (GetAsyncKeyState(static_cast<int>(key)) & 0x8000) != 0;
}

// The exception a debugger takes for "name this thread" (documented by Visual Studio).
export void set_thread_name(DWORD thread_id, const char* name)
{
	constexpr DWORD MS_VC_EXCEPTION = 0x406D1388;

#pragma pack(push, 8)
	struct
	{
		DWORD  type = 0x1000;
		LPCSTR name;
		DWORD  thread_id;
		DWORD  flags = 0;
	} info;
#pragma pack(pop)
	info.name      = name;
	info.thread_id = thread_id;

	__try
	{
		RaiseException(MS_VC_EXCEPTION, 0, sizeof(info) / sizeof(ULONG_PTR), reinterpret_cast<ULONG_PTR*>(&info));
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
	}
}
