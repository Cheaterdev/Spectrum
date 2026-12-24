#pragma once
// Windows result codes as C++ types. A plain header, so the bridge .cpp files that cannot import modules use it
// too; module code gets it from `import windows;`. The SDK macros are only read here.
#include <windows.h>

enum class WinResult : HRESULT
{
	None        = S_OK,
	Fail        = E_FAIL,
	NoInterface = E_NOINTERFACE,
	BadPointer  = E_POINTER,
	InvalidArg  = E_INVALIDARG,
};

// The other family of codes: what Win32 functions that return LONG give back.
enum class WinError : LONG
{
	None = ERROR_SUCCESS,
};

// Not the same as comparing with None: there are several success codes.
constexpr bool failed(HRESULT hr) { return hr < 0; }
constexpr bool succeeded(HRESULT hr) { return hr >= 0; }

constexpr bool operator==(HRESULT hr, WinResult r) { return hr == static_cast<HRESULT>(r); }
constexpr bool operator==(LONG error, WinError e) { return error == static_cast<LONG>(e); }

// For COM callbacks, which have to return a plain HRESULT.
constexpr HRESULT to_native(WinResult r) { return static_cast<HRESULT>(r); }
