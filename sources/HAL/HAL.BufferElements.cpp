module HAL;
import Core;

namespace
{
	template<class... T>
	member_item::ptr describe_one_of(const std::type_info& type, void* data, uint64 count)
	{
		member_item::ptr result;
		((type == typeid(T) && (result = object_tree_serializer::describe(std::span(static_cast<T*>(data), count)))) || ...);
		return result;
	}

	// A function, because globals of other files add to it before this file's are initialized.
	std::vector<HAL::ElementDescriber::Function>& describers()
	{
		static std::vector<HAL::ElementDescriber::Function> list;
		return list;
	}
}

HAL::ElementDescriber::ElementDescriber(Function describe)
{
	describers().push_back(describe);
}

member_item::ptr HAL::describe_elements(const std::type_info& type, void* data, uint64 count)
{
	for (auto describe : describers())
		if (auto result = describe(type, data, count))
			return result;

	if (auto result = describe_one_of<
		uint, uint2, uint3, uint4,
		int, ivec2, ivec3, ivec4,
		float, float2, float3, float4,
		uint64, std::byte, ShaderIdentifier, InstanceDesc,
		DispatchArguments, DispatchMeshArguments, DispatchRaysArguments, DrawIndexedArguments, DrawMeshCommand
	>(type, data, count))
		return result;

	auto unknown = std::make_shared<member_item>(L"No view for this type: add it to HAL.BufferElements.cpp");
	unknown->type = convert(std::string(type.name()));
	return unknown;
}
