#pragma once
// sl_dlss.h/sl_dlss_d.h aren't self-contained (assume sl.h came first), so
// this aggregating header establishes the required order — same fix as cereal's cereal_includes.h.
//
// The import must precede every #include: the header unit brings the STL include guards, so the STL
// is not compiled into this one a second time.
import "stl/stl_includes.h";
#include <streamline/sl.h>

#include <streamline/sl_dlss.h>     // Super Resolution   (sl::kFeatureDLSS)
#include <streamline/sl_dlss_d.h>   // Ray Reconstruction (sl::kFeatureDLSS_RR)
