module RenderSystem;

import HAL;
import Core;
import Generated.RenderSystem;
import Generated.Meshes.Common;
import Generated.Shadows.VSM.Common;

std::shared_ptr<HAL::Device> RenderSystem::select_adapter()
{
	HAL::init();

	HAL::Adapter::ptr result, any_result;
	std::string result_name;
	HAL::Adapters::get().enumerate([&](HAL::Adapter::ptr adapter)
	{
		const auto desc = adapter->get_info();
		Log::get() << "adapter: " << desc.name << Log::endl;

		const auto props = HAL::Device::probe(adapter);

		// SPECTRUM_ADAPTER=<part of the name> (e.g. AMD) restricts selection to
		// matching adapters -- to run on a second GPU of the same machine.
		if (const char* wanted = std::getenv("SPECTRUM_ADAPTER"); wanted && *wanted)
		{
			const std::wstring wanted_w(wanted, wanted + std::strlen(wanted));
			if (!desc.name.contains(wanted_w))
				return;
		}

		if (!result && props.mesh_shader && props.full_bindless &&
			!desc.name.contains(L"Basic"))
		{
			result = adapter;
			result_name = props.name;
		}
		else if (props.full_bindless && !any_result)
		{
			any_result = adapter;
		}
	});

	if (!result)
	{
		result = any_result;
		if (result)
			result_name = HAL::Device::probe(result).name;
	}
	if (!result) return nullptr;

	Log::get() << "Selected adapter: " << result_name << Log::endl;

	HAL::DeviceDesc dev_desc;
	dev_desc.adapter = result;
	return std::make_shared<HAL::Device>(dev_desc);
}

// What the UI draws with. Utility has the copy to a swapchain of another format.
static bool is_boot_set(const PSOSet* set)
{
	return set == &PSOSets::UI() || set == &PSOSets::Utility();
}

static void build_psos(HAL::Device& device, bool background)
{
	ScopedCounter counter("pso init");
	auto& psos = device.get_engine_pso_holder();
	const auto sets = all_pso_sets();

	for (auto set : sets)
		psos.add(device, *set);

	for (auto set : sets)
		if (!background || is_boot_set(set))
			psos.get_build(*set).start(task_priority::Normal);

	for (auto set : sets)
		if (!background || is_boot_set(set))
			psos.get_build(*set).wait();
}

void RenderSystem::build_background_psos()
{
	for (auto set : all_pso_sets())
		if (!is_boot_set(set))
			device->get_engine_pso_holder().get_build(*set).start(task_priority::Low);
}

std::shared_ptr<RenderSystem> RenderSystem::create_singleton()
{
	auto device = select_adapter();
	if (!device) return nullptr;

	device->init_managers();

	// The shaders of a DrawMeshCommand's draws fetch these tables by draw id (draw_data.hlsl) rather than from
	// their slots, which stay unbound during the draw.
	auto& draw_mesh_slots = device->get_engine_pso_holder().get_command(IndirectCommands::DrawMeshCommand).slots;
	for (auto slot : { Slots::Meshes::MeshInfo::ID, Slots::Meshes::MeshInstanceInfo::ID, Slots::Meshes::MaterialInfo::ID,
					   Slots::Shadows::VSM::VSMPageBatch::ID })
		draw_mesh_slots.merge(slot);

	build_psos(*device, background_startup);

	return std::make_shared<RenderSystem>(std::move(device));
}
