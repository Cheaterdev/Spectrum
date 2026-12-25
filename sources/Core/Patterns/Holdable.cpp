module Core:Holdable;

import :Data;

holder holder::clone()
{
	holder result;
	for (const auto& [a, b] : objects)
	{
		result.objects[a] = b;
	}
	return result;
}

universal_context universal_context::clone()
{
	universal_context result;
	result.holder = holder.clone();
	return result;
}
