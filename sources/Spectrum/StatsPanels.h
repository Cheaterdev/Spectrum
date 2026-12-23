#pragma once
import Core;
import GUI;

// The Stats, Quanta and Textures tabs: memory and streaming numbers plotted over time.
class StatsPanels
{
	using stat_graph = GUI::Elements::stat_graph;

	stat_graph::ptr graph_fps;
	stat_graph::ptr graph_frametime;
	stat_graph::ptr graph_vram;
	stat_graph::ptr graph_upload;
	stat_graph::ptr graph_readback;

	// What the page streamer did (Quanta::Residency::stats()).
	stat_graph::ptr graph_quanta_loaded;
	stat_graph::ptr graph_quanta_requests;
	stat_graph::ptr graph_quanta_evicted;
	stat_graph::ptr graph_quanta_in_flight;
	stat_graph::ptr graph_quanta_pool_used;

	// The same for the texture tile streamer (TextureStreaming::Manager::stats()).
	stat_graph::ptr graph_texture_loaded;
	stat_graph::ptr graph_texture_requests;
	stat_graph::ptr graph_texture_evicted;
	stat_graph::ptr graph_texture_in_flight;
	stat_graph::ptr graph_texture_pool_used;

public:
	void add_pages(GUI::Elements::tab_control& tabs);

	// Called once per frame, from a pool thread.
	void push(float frame_dt);
};
