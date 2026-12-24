export module vulkan;
export import "vulkan_includes.h";

// ---- Macro re-exports ---------------------------------------------------
// C++20 named modules cannot export preprocessor macros, so any Vulkan macro
// used as a value in module code must be re-exported as a real C++ entity.
//
// VK_NULL_HANDLE is `#define VK_NULL_HANDLE 0`.  We re-export it as `nullptr`
// rather than an integer constant: on x64 (VK_USE_64_BIT_PTR_DEFINES) every
// Vulkan handle is a pointer type, and only a null-pointer constant — not a
// constexpr int 0 — is assignable to a pointer.  All inline header code that
// needs the macro (e.g. VMA) was already parsed above with the macro active,
// so undefining it here is safe.
#undef VK_NULL_HANDLE
export inline constexpr decltype(nullptr) VK_NULL_HANDLE = nullptr;

// Sentinel values used in subresource ranges and buffer sizes.
#undef VK_REMAINING_MIP_LEVELS
export inline constexpr uint32_t VK_REMAINING_MIP_LEVELS   = (~0U);

#undef VK_REMAINING_ARRAY_LAYERS
export inline constexpr uint32_t VK_REMAINING_ARRAY_LAYERS = (~0U);

#undef VK_WHOLE_SIZE
export inline constexpr uint64_t VK_WHOLE_SIZE              = (~0ULL);

// Macros and the static-const flag values that the header unit cannot carry (see gen_exports.py).
#include "vulkan_exports.inc"
