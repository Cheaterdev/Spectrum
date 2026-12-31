// Skribidi — bidi text layout, editing and glyph/icon rasterization
// (build/vcpkg/ports/skribidi). Header-unit re-export, same shape as the
// nrd/magic_enum wrappers; the C API is exposed as-is, RAII lives with the
// engine-side text system that owns these objects.
export module skribidi;

export import "skribidi_includes.h";
