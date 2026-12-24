// Android stand-in for Modules/windows/windows.ixx: only the Win32 surface the
// ported layers actually use, backed by bionic / logcat. Grow it per layer.
module;

#include <android/log.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <wchar.h>
#include <sys/prctl.h>
#include <unistd.h>

export module windows;

export {

using BOOL = int;
using WORD = uint16_t;
using DWORD = uint32_t;
using HRESULT = long;
using ULONG_PTR = uintptr_t;
using LPCSTR = const char*;
using LPSTR = char*;
using LPCWSTR = const wchar_t*;

// A window handle is an ANativeWindow* on Android; opaque to everything but the swapchain.
using HWND = void*;
using HINSTANCE = void*;

// A struct rather than void*: Core does static_cast<HANDLE>(thread->native_handle()),
// and pthread_t is an integer on bionic, which cannot be cast to a pointer type.
struct HANDLE
{
    uintptr_t value = 0;
    constexpr HANDLE() = default;
    constexpr explicit HANDLE(uintptr_t v) : value(v) {}
    constexpr explicit operator bool() const { return value != 0; }
    friend constexpr bool operator==(HANDLE, HANDLE) = default;
};

// ---- The names of Modules/windows/windows.ixx, with the Windows values spelled out ----
enum class ConsoleColor : WORD
{
    Blue = 0x1, Green = 0x2, Red = 0x4, Yellow = Red | Green, White = Red | Green | Blue, Intensity = 0x8,
};
void enum_flags(ConsoleColor);

enum class CodePage : unsigned int { Ansi = 0, Utf8 = 65001 };

// Letters and digits are their ASCII codes: KeyCode('A').
enum class KeyCode : int
{
    MousePress = -1,   // not a key: how the GUI's key hooks are told about one
    None = 0,
    Back = 0x08, Tab = 0x09, Return = 0x0D, Shift = 0x10, Control = 0x11, Alt = 0x12, Escape = 0x1B, Space = 0x20,
    PageUp = 0x21, PageDown = 0x22, End = 0x23, Home = 0x24, Left = 0x25, Up = 0x26, Right = 0x27, Down = 0x28,
    Insert = 0x2D, Delete = 0x2E, F1 = 0x70, F5 = 0x74, F12 = 0x7B,
};

// Debug hotkeys poll the keyboard; there is no hardware keyboard to poll.
inline bool is_key_down(KeyCode) { return false; }

namespace Windows
{
    inline constexpr HANDLE InvalidHandle{~uintptr_t(0)};
    inline constexpr DWORD StdInput  = DWORD(-10);
    inline constexpr DWORD StdOutput = DWORD(-11);
}

// MSVC CRT; lives here because the files using it all `import windows`.
inline int strerror_s(char* buffer, size_t size, int errnum)
{
    if (!buffer || size == 0)
        return 22; // EINVAL
    strncpy(buffer, strerror(errnum), size - 1);
    buffer[size - 1] = '\0';
    return 0;
}

inline DWORD GetCurrentThreadId() { return static_cast<DWORD>(gettid()); }

inline DWORD GetThreadId(HANDLE thread)
{
    return static_cast<DWORD>(pthread_gettid_np(static_cast<pthread_t>(thread.value)));
}

// The console is logcat here; there is no console window to allocate or recolor.
inline HANDLE GetStdHandle(DWORD) { return HANDLE{1}; }
inline BOOL AllocConsole() { return 1; }
inline BOOL FreeConsole() { return 1; }
inline BOOL SetConsoleTitleW(LPCWSTR) { return 1; }
inline BOOL SetConsoleTextAttribute(HANDLE, WORD) { return 1; }

inline BOOL WriteConsoleA(HANDLE, const void* buffer, DWORD chars, DWORD*, void*)
{
    __android_log_print(ANDROID_LOG_INFO, "Spectrum", "%.*s", static_cast<int>(chars), static_cast<const char*>(buffer));
    return 1;
}

inline void OutputDebugStringA(LPCSTR text) { __android_log_write(ANDROID_LOG_DEBUG, "Spectrum", text); }

// No dialogs here: log the message and take the affirmative answer.
inline void show_error(const char* text) { __android_log_write(ANDROID_LOG_ERROR, "Spectrum", text); }

inline bool ask_yes_no(const char* text, const char* caption)
{
    __android_log_print(ANDROID_LOG_WARN, "Spectrum", "[%s] %s", caption, text);
    return true;
}

// Mouse cursors: the system draws the pointer on Android (touch); these only keep the GUI's
// cursor table compiling. Distinct strings stand in for the MAKEINTRESOURCE ids.
using LPCTSTR = const char*;
using HCURSOR = void*;
inline constexpr LPCTSTR IDC_ARROW = "IDC_ARROW", IDC_IBEAM = "IDC_IBEAM", IDC_SIZENS = "IDC_SIZENS",
                         IDC_SIZEWE = "IDC_SIZEWE", IDC_SIZENWSE = "IDC_SIZENWSE", IDC_SIZENESW = "IDC_SIZENESW",
                         IDC_SIZEALL = "IDC_SIZEALL", IDC_NO = "IDC_NO", IDC_WAIT = "IDC_WAIT", IDC_HAND = "IDC_HAND";
inline HCURSOR LoadCursor(HINSTANCE, LPCTSTR) { return nullptr; }
inline HCURSOR SetCursor(HCURSOR) { return nullptr; }

// TextEngine looks for system fonts under <windows dir>\Fonts; Android keeps them in /system/fonts.
inline unsigned int GetWindowsDirectoryA(char* buffer, unsigned int size)
{
    const char* dir = "/system";
    unsigned int n = static_cast<unsigned int>(strlen(dir));
    if (buffer && size > n)
        memcpy(buffer, dir, n + 1);
    return n;
}

// UTF-16 (Windows) <-> UTF-8: wchar_t is 32-bit on Android, so this is UTF-32 <-> UTF-8.
inline int WideCharToMultiByte(unsigned int, DWORD, const wchar_t* src, int src_len, char* dst, int dst_len,
                               const char*, BOOL*)
{
    if (src_len < 0)
        src_len = static_cast<int>(wcslen(src)) + 1;
    int written = 0;
    auto put = [&](unsigned char c) { if (dst && written < dst_len) dst[written] = static_cast<char>(c); ++written; };
    for (int i = 0; i < src_len; ++i)
    {
        unsigned int c = static_cast<unsigned int>(src[i]);
        if (c < 0x80) put(static_cast<unsigned char>(c));
        else if (c < 0x800) { put(0xC0 | (c >> 6)); put(0x80 | (c & 0x3F)); }
        else if (c < 0x10000) { put(0xE0 | (c >> 12)); put(0x80 | ((c >> 6) & 0x3F)); put(0x80 | (c & 0x3F)); }
        else { put(0xF0 | (c >> 18)); put(0x80 | ((c >> 12) & 0x3F)); put(0x80 | ((c >> 6) & 0x3F)); put(0x80 | (c & 0x3F)); }
    }
    return written;
}

inline int MultiByteToWideChar(unsigned int, DWORD, const char* src, int src_len, wchar_t* dst, int dst_len)
{
    if (src_len < 0)
        src_len = static_cast<int>(strlen(src)) + 1;
    int written = 0;
    auto put = [&](unsigned int c) { if (dst && written < dst_len) dst[written] = static_cast<wchar_t>(c); ++written; };
    for (int i = 0; i < src_len;)
    {
        unsigned int c = static_cast<unsigned char>(src[i]);
        int extra = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
        if (extra) c &= (0x3F >> extra);
        ++i;
        for (; extra > 0 && i < src_len; --extra, ++i)
            c = (c << 6) | (static_cast<unsigned char>(src[i]) & 0x3F);
        put(c);
    }
    return written;
}

// bionic can only rename the calling thread (prctl).
inline void set_thread_name(DWORD thread_id, const char* name)
{
    if (thread_id == GetCurrentThreadId())
        prctl(PR_SET_NAME, name);
}

}
