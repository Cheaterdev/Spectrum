module Graphics:BlueNoise;
import RenderSystem;
import :FrameGraphContext;

import HAL;
import Generated.Utility;

using namespace HAL;
using namespace FrameGraph;

namespace _1spp
{
#include "samplerCPP/samplerBlueNoiseErrorDistribution_128x128_OptimizedFor_2d2d2d2d_1spp.h"
}

struct
{
	std::span<std::int32_t> sobol_buffer;
	std::span<std::int32_t> ranking_tile_buffer;
	std::span<std::int32_t> scrambling_tile_buffer;
}
const blue_noise_sampler_state =
{
	const_cast<std::remove_const<decltype(_1spp::sobol_256spp_256d)>::type&>(_1spp::sobol_256spp_256d),
	const_cast<std::remove_const<decltype(_1spp::rankingTile)>::type&>(_1spp::rankingTile),
	const_cast<std::remove_const<decltype(_1spp::scramblingTile)>::type&>(_1spp::scramblingTile)
};

BlueNoise::BlueNoise()
{
	linear_allocator allocator;

	auto sobol_handle     = allocator.allocate<std::int32_t>(blue_noise_sampler_state.sobol_buffer.size_bytes());
	auto ranking_handle   = allocator.allocate<std::int32_t>(blue_noise_sampler_state.ranking_tile_buffer.size_bytes());
	auto scrambling_handle = allocator.allocate<std::int32_t>(blue_noise_sampler_state.scrambling_tile_buffer.size_bytes());

	buffer = std::make_shared<HAL::Buffer>(RenderSystem::get().get_device(), HAL::ResourceDesc::buffer(allocator.get_max_usage()), HAL::HeapType::DEFAULT);

	sobol_buffer_view = buffer->create_view<HAL::StructuredBufferView<int32_t>>(
		RenderSystem::get().get_device().get_static_gpu_data(),
		HAL::StructuredBufferViewDesc{
			sobol_handle.get_offset(),
			sobol_handle.get_size(),
			CounterType::None
		});

	ranking_buffer_view = buffer->create_view<HAL::StructuredBufferView<int32_t>>(
		RenderSystem::get().get_device().get_static_gpu_data(),
		HAL::StructuredBufferViewDesc{
			ranking_handle.get_offset(),
			ranking_handle.get_size(),
			CounterType::None
		});

	scrambling_buffer_view = buffer->create_view<HAL::StructuredBufferView<int32_t>>(
		RenderSystem::get().get_device().get_static_gpu_data(),
		HAL::StructuredBufferViewDesc{
			scrambling_handle.get_offset(),
			scrambling_handle.get_size(),
			CounterType::None
		});

	auto list = RenderSystem::get().get_device().get_upload_list();
	list->get_copy().update(sobol_buffer_view,     0, blue_noise_sampler_state.sobol_buffer);
	list->get_copy().update(ranking_buffer_view,   0, blue_noise_sampler_state.ranking_tile_buffer);
	list->get_copy().update(scrambling_buffer_view, 0, blue_noise_sampler_state.scrambling_tile_buffer);

	list->execute_and_wait();

	// ---- Pass function members ------------------------------------------------

	// setup() is fully generated (BlueNoise.prism's own [RunAlways]).

	bluenoise_render = [this](Passes::Utility::BlueNoise::Context& data, FrameGraph::FrameContext& context)
	{
		auto& compute = context.get_list()->get_compute();
		compute.set_pipeline<PSOS::Utility::BlueNoise>();

		Slots::Utility::BlueNoise blue_data;
		blue_data.GetFrame_index()            = static_cast<uint>(context.graph->get_context<TimeInfo>().frame);
		blue_data.GetSobol_buffer()           = HLSL::StructuredBuffer<uint>(sobol_buffer_view.structured_buffer);
		blue_data.GetRanking_tile_buffer()    = HLSL::StructuredBuffer<uint>(ranking_buffer_view.structured_buffer);
		blue_data.GetScrambling_tile_buffer() = HLSL::StructuredBuffer<uint>(scrambling_buffer_view.structured_buffer);
		blue_data.GetBlue_noise_texture()     = data.BlueNoise->rw_texture_2d;
		compute.set(blue_data);

		compute.dispatch(data.BlueNoise->get_size());
	};
}
