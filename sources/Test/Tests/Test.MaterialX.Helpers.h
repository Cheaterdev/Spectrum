#pragma once
// Included after the imports by the Test.MaterialX*.ixx files.
namespace
{
	void ensure_library()
	{
		if (MaterialXLibrary::get().get_all().empty())
			MaterialXLibrary::get().register_nodes(to_path(L"materialx"), to_path(L"shaders/materialx/mx_stdlib.hlsl"));
	}
}
