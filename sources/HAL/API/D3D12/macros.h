#pragma once
// D3D12 result-checking macro for HAL and all dependent projects.
// Included by HAL/Defines.h via forced include.
// STRINGIZE is inherited from Core/Utils/utils_macros.h â€” not redefined here.

#ifndef TEST
#  define TEST(device, x)  (device).process_result(x, STRINGIZE(x))
#endif

// The two arguments of a COM creation call. The one SDK macro kept: no C++ form of it reads better.
// Only the name comes from here; IID_PPV_ARGS_Helper is the SDK's function.
#ifndef IID_PPV_ARGS
#  define IID_PPV_ARGS(ppType)  __uuidof(**(ppType)), IID_PPV_ARGS_Helper(ppType)
#endif
