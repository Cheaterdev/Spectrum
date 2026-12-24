#pragma once
// Must precede every #include: the header unit brings the STL include guards, so the STL is not
// compiled into this one a second time.
import "stl/stl_includes.h";
// magic_enum wrapper.
// Range configuration is local to this wrapper — magic_enum needs these set
// before its headers are parsed into the IFC.
// Every value up to the maximum is tried for each enum, in each file that uses its names, so keep this
// low: an enum with larger values gets ENUM_MAX (Core/Defines.h) instead. 255 covers DXGI_FORMAT (191).
#ifndef MAGIC_ENUM_RANGE_MIN
#  define MAGIC_ENUM_RANGE_MIN 0
#  define MAGIC_ENUM_RANGE_MAX 255
#endif
#include <magic_enum/magic_enum_all.hpp>
