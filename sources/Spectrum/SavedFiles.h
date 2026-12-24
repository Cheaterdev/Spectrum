#pragma once
import Core;
import Graphics;

// The files the app itself saves in the working directory. In a file of their own because each one compiles the
// serialization of everything a scene or a graph holds.

// scene.dat; throws when it cannot be read.
void load_scene(Scene& scene);
void save_scene(Scene& scene);

// graph.flg, null when there is none.
::FlowGraph::Graph::ptr load_flow_graph();
