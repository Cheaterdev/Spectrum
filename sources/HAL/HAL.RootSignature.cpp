module HAL:RootSignature;
import Core;
import :Types;
import :Sampler;
import :SlotID;

namespace HAL
{
	DescriptorTable::DescriptorTable(DescriptorRange _range, ShaderVisibility _visibility, uint _offset, uint _count, uint space)
		: range(_range), space(space), visibility(_visibility), offset(_offset), count(_count)
	{
	}

	DescriptorConstBuffer::DescriptorConstBuffer(uint _offset, ShaderVisibility _visibility, uint space)
		: visibility(_visibility), offset(_offset), space(space)
	{
	}

	DescriptorSRV::DescriptorSRV(uint _offset, ShaderVisibility _visibility, uint space)
		: visibility(_visibility), offset(_offset), space(space)
	{
	}

	DescriptorUAV::DescriptorUAV(uint _offset, ShaderVisibility _visibility, uint space)
		: visibility(_visibility), offset(_offset), space(space)
	{
	}

	DescriptorConstants::DescriptorConstants(uint offset, uint _count, ShaderVisibility _visibility, uint space)
		: offset(offset), visibility(_visibility), count(_count), space(space)
	{
	}

	RootSignatureDesc::Helper RootSignatureDesc::operator[](uint i)
	{
		return Helper(i, parameters[i]);
	}

	void RootSignatureDesc::remove(uint i) { parameters.erase(i); }

	const std::map<RootSignatureDesc::Position, SamplerDesc>& RootSignatureDesc::samplers() const
	{
		return sampler_map;
	}

	void RootSignatureDesc::set_sampler(uint i, uint space, ShaderVisibility visibility, SamplerDesc desc)
	{
		sampler_map[{i, space}] = desc;
	}

	void RootSignatureDesc::set_type(RootSignatureType type) { this->type = type; }

	void RootSignatureDesc::Helper::operator=(const DescriptorTable& table) { v = table; }
	void RootSignatureDesc::Helper::operator=(const DescriptorConstBuffer& table) { v = table; }
	void RootSignatureDesc::Helper::operator=(const DescriptorSRV& table) { v = table; }
	void RootSignatureDesc::Helper::operator=(const DescriptorUAV& table) { v = table; }
	void RootSignatureDesc::Helper::operator=(const DescriptorConstants& table) { v = table; }

	RootSignatureDesc::Helper::Helper(uint index, ParameterType& v) : index(index), v(v) {}
	RootSignatureDesc::Helper::Helper(const Helper& h) : index(h.index), v(h.v) {}

	const RootSignatureDesc& RootSignature::get_desc() const { return desc; }
	Device& RootSignature::get_device() { return device; }

	RootSignature::ptr RootSignature::create_global(Device& device, const std::vector<uint>& local_constants)
	{
		RootSignatureDesc desc;
		for (uint i = 0; i < root_constant_count; ++i)
			desc[i] = DescriptorConstants(i, 1, ShaderVisibility::ALL, i);

		// Replaced, not removed: parameters are numbered by position, so without it every later constant would
		// be one number lower than its shaders and set_const_buffer() expect (D3D12 #709). No shader declares
		// anything in a register space this high.
		constexpr uint placeholder_space = 1000;
		for (uint i : local_constants)
			desc[i] = DescriptorConstants(0, 1, ShaderVisibility::ALL, placeholder_space + i);

		for (uint i = 0; i < Samplers::static_samplers.size(); ++i)
			desc.set_sampler(i, 0, ShaderVisibility::ALL, *Samplers::static_samplers[i]);

		return std::make_shared<RootSignature>(device, desc);
	}

	RootSignature::ptr RootSignature::create_local(Device& device, const std::vector<uint>& constants)
	{
		RootSignatureDesc desc;
		desc.set_type(RootSignatureType::Local);
		for (uint i : constants)
			desc[i] = DescriptorConstants(i, 1, ShaderVisibility::ALL, i);

		return std::make_shared<RootSignature>(device, desc);
	}
}
