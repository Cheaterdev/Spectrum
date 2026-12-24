module;
#include <cerrno>

export module stl.core;
export import "stl_includes.h";

export inline int current_errno() noexcept { return errno; }
