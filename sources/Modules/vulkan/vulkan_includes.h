#pragma once
// vulkan_includes.h — Vulkan API declarations for use as a C++20 header unit.
// Included by vulkan.ixx via  export import "vulkan_includes.h".
// Provides VkXxx types, vulkan_win32 surface extension, and VMA declarations.
// VMA_IMPLEMENTATION is defined in vulkan.cpp (global module fragment) so the
// implementation symbols are compiled exactly once.

#define VK_USE_PLATFORM_WIN32_KHR
#include <vulkan/vulkan.h>
#include <vulkan/vulkan_win32.h>
// vcpkg installs VMA under the vma/ subdirectory.
#include <vma/vk_mem_alloc.h>
