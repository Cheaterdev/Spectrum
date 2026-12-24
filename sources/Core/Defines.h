#pragma once
// =============================================================================
// Core/Defines.h  —  CORE LAYER
// Macro entry-point for the Core subproject and everything that depends on it.
// The bottom of the Defines.h chain (Modules has none). Pulls in each canonical macro
// header by #include so there is exactly one definition site per macro group.
// =============================================================================
// ---- Token utilities, compiler helpers, thread-safety annotations ----------
#include "utils/utils_macros.h"

// ============================================================================
// Assert
// ============================================================================

// The per-platform half (CORE_ASSERT_FAIL, and on Windows the inline assert_fail it calls) is
// Core/<Platform>/Defines.Platform.h; the project's include path picks the folder.
#include "Defines.Platform.h"

#ifndef DEV
#  define ASSERT(expr)  ((void)0)
#else
#  define ASSERT(expr)  ((!!(expr)) ? (void)0 : CORE_ASSERT_FAIL(#expr, __FILE__, __LINE__))
#endif

// ---- Enum names ------------------------------------------------------------
// Only for an enum with values above 255: without it those values silently have no name (logs,
// Variable<T>, enum_array). Goes right after the enum, in its namespace:
//     enum class Access : uint { ..., CopyDest = 0x400 };
//     ENUM_MAX(Access, 0x400)
// A smaller maximum than 255 is fine too, and makes files that use the names compile faster.
#define ENUM_MAX(Enum, Max) \
    constexpr auto magic_enum_define_range_adl(Enum) { return magic_enum::customize::adl_info().minmax<0, int(Max)>(); }

// ---- Profiling macros -------------------------------------------------------
#include "Profiling/macros.h"

// ---- Serialization helpers --------------------------------------------------
#include "Serialization/serialization_defines.h"
