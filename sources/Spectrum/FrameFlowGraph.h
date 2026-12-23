#pragma once
import Core;
import FrameGraph;

// The passes of one frame and the resources between them, as a node graph.
class FrameFlowGraph : public ::FlowGraph::graph
{
public:
	void fill(FrameGraph::Graph& graph);
};
