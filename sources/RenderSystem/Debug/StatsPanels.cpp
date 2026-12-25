module Graphics:StatsPanels;
import RenderSystem;

import :Quanta;
import :QuantaResidency;
import :Streaming;
import :TextureStreaming;
import HAL;

namespace
{
	GUI::Base::ptr create_panel()
	{
		auto panel = std::make_shared<GUI::Base>();
		panel->docking      = GUI::Dock::Fill;
		panel->width_size   = GUI::SizeType::MatchParent;
		panel->height_size  = GUI::SizeType::MatchParent;
		return panel;
	}

	GUI::Elements::StatGraph::ptr add_graph(const GUI::Base::ptr& panel, const char* title, float min_range)
	{
		GUI::Elements::StatGraph::ptr graph(new GUI::Elements::StatGraph());
		graph->title     = title;
		graph->size      = {0, 70};
		graph->min_range = min_range;
		graph->mode      = GUI::Elements::StatGraph::DrawMode::Lines;
		panel->add_child(graph);
		return graph;
	}

	GUI::Elements::StatGraph::ptr add_graph(const GUI::Base::ptr& panel, const char* title, float min_range, float4 color)
	{
		auto graph = add_graph(panel, title, min_range);
		graph->line_color = color;
		graph->fill_color = { color.x, color.y, color.z, 0.15f };
		return graph;
	}
}

void StatsPanels::add_pages(GUI::Elements::TabControl& tabs)
{
	auto stats_panel = create_panel();
	graph_fps       = add_graph(stats_panel, "FPS", 150.0f);
	graph_frametime = add_graph(stats_panel, "Frame Time", 20.0f,    {0.95f, 0.70f, 0.20f, 1.00f});
	graph_vram      = add_graph(stats_panel, "VRAM", 100.0f,         {0.90f, 0.30f, 0.30f, 1.00f});
	graph_upload    = add_graph(stats_panel, "Upload Heap", 50.0f,   {0.40f, 0.70f, 1.00f, 1.00f});
	graph_readback  = add_graph(stats_panel, "Readback Heap", 50.0f, {1.00f, 0.60f, 0.20f, 1.00f});
	graph_frametime->unit = "ms";
	graph_upload->unit    = "MB";
	graph_readback->unit  = "MB";
	tabs.add_page("Stats", stats_panel);

	auto quanta_panel = create_panel();
	graph_quanta_loaded    = add_graph(quanta_panel, "Pages loaded / frame", 8.0f,    {0.35f, 0.80f, 0.45f, 1.00f});
	graph_quanta_requests  = add_graph(quanta_panel, "Requests (wanted pages)", 8.0f, {0.95f, 0.70f, 0.20f, 1.00f});
	graph_quanta_evicted   = add_graph(quanta_panel, "Pages evicted / frame", 8.0f,   {0.90f, 0.30f, 0.30f, 1.00f});
	graph_quanta_in_flight = add_graph(quanta_panel, "Pages in flight", 8.0f,         {0.40f, 0.70f, 1.00f, 1.00f});
	graph_quanta_pool_used = add_graph(quanta_panel, "Pool slots used", 16.0f,        {0.70f, 0.50f, 0.95f, 1.00f});
	tabs.add_page("Quanta", quanta_panel);

	auto texture_panel = create_panel();
	graph_texture_loaded    = add_graph(texture_panel, "Tiles loaded / frame", 8.0f,    {0.35f, 0.80f, 0.45f, 1.00f});
	graph_texture_requests  = add_graph(texture_panel, "Requests (wanted tiles)", 8.0f, {0.95f, 0.70f, 0.20f, 1.00f});
	graph_texture_evicted   = add_graph(texture_panel, "Tiles evicted / frame", 8.0f,   {0.90f, 0.30f, 0.30f, 1.00f});
	graph_texture_in_flight = add_graph(texture_panel, "Tiles in flight", 8.0f,         {0.40f, 0.70f, 1.00f, 1.00f});
	graph_texture_pool_used = add_graph(texture_panel, "Pool tiles used", 16.0f,        {0.70f, 0.50f, 0.95f, 1.00f});
	tabs.add_page("Textures", texture_panel);
}

void StatsPanels::push(float frame_dt)
{
	auto& dev = RenderSystem::get().get_device();
	if (graph_fps)       graph_fps->push(1.0f / frame_dt, frame_dt);
	if (graph_frametime) graph_frametime->push(frame_dt * 1000.0f, frame_dt);

	static float vram_accum = 0.0f;
	static size_t vram_cached = 0;
	vram_accum += frame_dt;
	if (vram_accum >= 1.0f) { vram_accum = 0.0f; vram_cached = dev.get_vram(); }
	if (graph_vram)      graph_vram->push((float)vram_cached, frame_dt);

	if (graph_upload)    graph_upload->push((float)dev.get_upload_heap(), frame_dt);
	if (graph_readback)  graph_readback->push((float)dev.get_readback_heap(), frame_dt);

	// Not get() first: that would build the residency (and its buffers) just for the graphs.
	if (graph_quanta_loaded && Quanta::Residency::is_good())
	{
		static uint64_t previous_loads = 0, previous_evictions = 0;
		const Quanta::StreamStats s = Quanta::Residency::get().stats();
		graph_quanta_loaded->push((float)(s.loads - previous_loads), frame_dt);
		graph_quanta_evicted->push((float)(s.evictions - previous_evictions), frame_dt);
		graph_quanta_requests->push((float)s.wanted, frame_dt);
		graph_quanta_in_flight->push((float)s.loading_pages, frame_dt);
		graph_quanta_pool_used->push((float)(s.pool_pages - s.free_pages), frame_dt);

		previous_loads = s.loads;
		previous_evictions = s.evictions;
	}

	if (graph_texture_loaded && TextureStreaming::Manager::is_good())
	{
		static uint64_t previous_loads = 0, previous_evictions = 0;
		const Streaming::Stats s = TextureStreaming::Manager::get().stats();

		graph_texture_loaded->push((float)(s.loads - previous_loads), frame_dt);
		graph_texture_evicted->push((float)(s.evictions - previous_evictions), frame_dt);
		graph_texture_requests->push((float)s.wanted, frame_dt);
		graph_texture_in_flight->push((float)s.loading_pages, frame_dt);
		graph_texture_pool_used->push((float)(s.pool_pages - s.free_pages), frame_dt);

		previous_loads = s.loads;
		previous_evictions = s.evictions;
	}
}
