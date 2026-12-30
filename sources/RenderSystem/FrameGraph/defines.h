#pragma once
// H(x) is canonically defined in RenderSystem/Defines.h and is available via
// the forced include once the Sharpmake-generated project is regenerated.
// FrameGraph.Debug.ixx re-exports it for the files that import FrameGraphDebug.
// The #ifndef guard prevents a redefinition once the forced include is active.
#ifndef H
#  define H(x) x = #x
#endif
