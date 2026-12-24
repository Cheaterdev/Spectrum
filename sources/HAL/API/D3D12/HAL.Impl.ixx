export module HAL:Impl;

import :Debug;
import d3d12;
import wrl;

export namespace HAL {

    void enable_gpu_debug();
    void enable_shader_model();
    void init();
}