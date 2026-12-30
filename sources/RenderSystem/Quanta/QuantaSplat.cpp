module Graphics:QuantaSplat;

import :QuantaSplat;

import RenderSystem;
import :PSSM;
import HAL;
import Core;
import Generated.Frame.Common;
import Generated.Quanta.Dev;


using namespace FrameGraph;
using namespace HAL;

namespace
{
	// No owning Quanta object exists yet, so a free-standing context, as DDGIGraph.cpp does for its toggles.
	VariableContext& quanta_context()
	{
		static auto ctx = VariableContext::create(L"Quanta");
		return *ctx;
	}

	Variable<bool> quanta_splat = { false, "Quanta splat", &quanta_context() };
	Variable<bool> quanta_draw = { false, "Quanta draw", &quanta_context() };
	Variable<float> shadow_lod_error = { 1.0f, "Shadow LOD error (px)", &quanta_context(), 0.25f, 16.0f };
	Variable<bool> rt_proxy = { true, "RT from Quanta cut", &quanta_context() };
	Variable<int> rt_triangles = { 100000, "RT triangle budget", &quanta_context(), 1000, 4000000 };
}

namespace Quanta
{
	bool splat_enabled()
	{
		return quanta_splat;
	}

	void set_splat_enabled(bool enabled)
	{
		quanta_splat = enabled;
	}

	bool draw_enabled()
	{
		return quanta_draw;
	}

	void set_draw_enabled(bool enabled)
	{
		quanta_draw = enabled;
	}

	float shadow_lod_pixels()
	{
		return shadow_lod_error;
	}

	bool rt_proxy_enabled()
	{
		return rt_proxy;
	}

	uint32_t rt_triangle_budget()
	{
		return static_cast<uint32_t>(rt_triangles);
	}
}

extern "C++" FrameGraph::SetupResult PassDefault<Passes::Quanta::Dev::QuantaSplat>::setup(
	Passes::Quanta::Dev::QuantaSplat::Context& data, FrameGraph::TaskBuilder& builder)
{
	if (!Quanta::splat_enabled())
		return FrameGraph::SetupResult::Disabled;
	return FrameGraph::SetupResult::NeedsRender;
}

extern "C++" void PassDefault<Passes::Quanta::Dev::QuantaSplat>::render(
	Passes::Quanta::Dev::QuantaSplat::Context& data, FrameContext& context)
{
	auto& scene = context.graph->get_context<SceneInfo>().scene;
	if (!scene)
		return;

	auto& residency = Quanta::Residency::get();

	{
		PROFILE(L"quanta_splat_upload");
		for (MeshAssetInstance* instance : scene->mesh_objects)
			for (auto& quanta : instance->mesh_asset->quanta)
				if (quanta)
					residency.pin(quanta);

		auto list = context.get_list();
		residency.prepare(list);
	}

	auto& compute = context.get_list()->get_compute();
	context.graph->set_slot(Slots::Frame::FrameInfo::ID, compute);
	compute.set_pipeline<PSOS::Quanta::Dev::QuantaSplat>();

	{
		PROFILE(L"quanta_splat_dispatch");
		for (MeshAssetInstance* instance : scene->mesh_objects)
		{
			auto& asset_quanta = instance->mesh_asset->quanta;

			for (size_t i = 0; i < instance->rendering.size(); i++)
			{
				const int mesh_id = instance->nodes[i].asset_node->mesh_id;
				if (mesh_id < 0 || size_t(mesh_id) >= asset_quanta.size() || !asset_quanta[mesh_id])
					continue;

				auto resident = residency.pin(asset_quanta[mesh_id]);

				Slots::Quanta::Dev::QuantaSplatData params;
				params.GetPages() = residency.pages.buffer.structured_buffer;
				params.GetGroups() = residency.groups.buffer.structured_buffer;
				params.GetNodes() = residency.nodes.buffer.structured_buffer;
				params.GetPage_slots() = residency.page_slots.buffer.structured_buffer;
				params.GetGroup_offset() = static_cast<uint>(resident->group_offset());
				params.GetDepth() = data.GBuffer_DepthMips->texture_2d;
				params.GetTarget() = data.ResultTexture->rw_texture_2d;
				params.GetWorld() = instance->rendering[i].global_mat;
				params.GetNode_offset() = static_cast<uint>(resident->node_offset());
				params.GetNode_count() = static_cast<uint>(resident->mesh->nodes.size());
				compute.set(params);

				compute.dispatch(uint3(resident->mesh->nodes.size() * 32, 1, 1), uint3(32, 1, 1));
			}
		}
	}
}
