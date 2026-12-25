export module Graphics:StatsPanels;

import Core;
import GUI;

// The Stats, Quanta and Textures tabs: memory and streaming numbers plotted over time.
export class StatsPanels
{
	using StatGraph = GUI::Elements::StatGraph;

	StatGraph::ptr graph_fps;
	StatGraph::ptr graph_frametime;
	StatGraph::ptr graph_vram;
	StatGraph::ptr graph_upload;
	StatGraph::ptr graph_readback;

	// What the page streamer did (Quanta::Residency::stats()).
	StatGraph::ptr graph_quanta_loaded;
	StatGraph::ptr graph_quanta_requests;
	StatGraph::ptr graph_quanta_evicted;
	StatGraph::ptr graph_quanta_in_flight;
	StatGraph::ptr graph_quanta_pool_used;

	// The same for the texture tile streamer (TextureStreaming::Manager::stats()).
	StatGraph::ptr graph_texture_loaded;
	StatGraph::ptr graph_texture_requests;
	StatGraph::ptr graph_texture_evicted;
	StatGraph::ptr graph_texture_in_flight;
	StatGraph::ptr graph_texture_pool_used;

public:
	void add_pages(GUI::Elements::TabControl& tabs);

	// Called once per frame, from a pool thread.
	void push(float frame_dt);
};
