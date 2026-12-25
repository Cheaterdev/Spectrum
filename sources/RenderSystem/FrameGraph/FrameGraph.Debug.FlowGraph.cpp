module FrameGraphDebug;
import RenderSystem;

import Core;
import HAL;
import GUI;
import FrameGraph;
import Graphics;

using namespace FrameGraph;
using namespace HAL;

namespace
{
class PassNode : public::FlowGraph::Node, public GUI::Elements::FlowGraph::VisualGraph
{
	FrameGraph::Graph& graph;
	std::wstring_view pass_name;

public:
	PassNode(FrameGraph::Graph& graph, std::wstring_view pass_name) : graph(graph), pass_name(pass_name)
	{}

	void operator()(::FlowGraph::GraphContext*) override
	{}

	GUI::Base::ptr create_editor_window() override
	{
		GUI::Elements::Image::ptr img(new GUI::Elements::Image);
		img->texture = Skin::get().shadow;
		img->padding = img->texture.padding;
		img->size = { 256, 256 };
		img->width_size = GUI::SizeType::Fixed;
		img->height_size = GUI::SizeType::Fixed;
		return img;
	}
};
}

void FrameFlowGraph::fill(FrameGraph::Graph& graph)
{
	std::map<ResourceAllocInfo*, ::FlowGraph::Parameter::ptr> resource_stages;
	std::map<Pass*, float> pass_positions;
	std::map<CommandListType, float> list_positions;


	for (auto& chain : graph.builder.alloc_resources)
	{
		if (chain.empty()) continue;
		auto& info = chain.active();
		if (info.passed)
		{
			auto input = register_input(info.name());
			resource_stages[&info] = input;
		}
	}
	uint offset = 0;
	for (auto pass : graph.builder.enabled_passes)
	{
		if (!pass->enabled)
			continue;

		auto node = std::make_shared<PassNode>(graph, pass->name.ptr);
		node->name = convert(std::wstring(pass->name.ptr)) + " " + std::to_string(pass->id);

		CommandListType pass_type = check(pass->flags & PassFlags::Compute)
			? CommandListType::COMPUTE
			: CommandListType::DIRECT;
		if (!pass->enabled)
		{
			node->color = float4(1, 0, 0, 1);
		}

		if (check(pass->flags & PassFlags::Required))
		{
			node->color = float4(1, 1, 0, 1);
		}

		float my_pos = list_positions[pass_type];

		for (auto& sync_pass : pass->sync_state.values)
		{
			if (!sync_pass) continue;
			my_pos = std::max(my_pos, pass_positions[const_cast<Pass*>(sync_pass)]);
		}

		node->pos = { my_pos + 800, check(pass->flags & PassFlags::Compute) * 500 };


		pass_positions[pass] = node->pos.x;
		list_positions[pass_type] = node->pos.x;

		register_node(node);
		offset = std::max(offset, uint(node->pos.x));

		for (auto& [version, resource_flags] : pass->used.resources)
		{
			auto* info = graph.builder.get(version);
			if (!info) continue;

			if (!FrameGraph::UsedResources::contains(pass->used.resource_creations, version))
			{
				auto input = node->register_input(info->name());
				auto prev = resource_stages[info];

				if (prev)
				{
					prev->link(input);
				}

				if (check(resource_flags & FrameGraph::writeable_flags))
				{
					auto output = node->register_output(info->name());
					resource_stages[info] = output;
				}
			}
		}


		for (auto& [version, resource_flags] : pass->used.resources)
		{
			auto* info = graph.builder.get(version);
			if (!info) continue;

			if (FrameGraph::UsedResources::contains(pass->used.resource_creations, version))
			{
				auto output = node->register_output(info->name());
				resource_stages[info] = output;
			}
		}
	}


	for (auto& chain : graph.builder.alloc_resources)
	{
		if (chain.empty()) continue;
		auto& info = chain.active();
		if (info.passed && check(info.flags & ResourceFlags::Required))
		{
			auto input = register_output(info.name());
			auto prev = resource_stages[&info];

			if (prev)
			{
				prev->link(input);
			}
		}
	}
	pos_in = { -800, 0 };
	pos_out = { offset + 800, 0 };
}
