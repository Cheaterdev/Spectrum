#pragma once
// Defined for every file in main.sharpmake.cs, so that this header is the only one to declare the GUID operator==.
#undef _SYS_GUID_OPERATOR_EQ_
#include <windows.h>
#include <windowsx.h>
#include <winerror.h>

#include <ShlObj.h>
#include <Shobjidl.h>
#include <Commdlg.h>

#include "win_result.h"
