export module GUI:FlowGraph.ParameterWindow;

import Core;
import :Base;

export namespace GUI
{
	namespace Elements
	{
		// An editor row for the variable: check box, slider or text box, combo box for enums, or just its name.
		Base::ptr create_property(VariableBase& elem);
	}
}
