export module HAL;

export import :Format;

export import :Types;
export import :Sampler;

// TODO: Should be private
export import :Utils;

export import :Device;
export import :Queue;
export import :Shader;
export import :ShaderCompiler;
export import :HLSL;

export import :Fence;
export import :RootSignature;
export import :Descriptors;
export import :DescriptorHeap;
export import :Heap;
export import :PagedAllocators;
export import :QueryHeap;
export import :HeapAllocators;
export import :TiledMemoryManager;
export import :ResourceStates;
export import :SubresRangeMap;
export import :ResourceViews;
export import :Resource;
export import :Resource.Buffer;
export import :Resource.Texture;
export import :SwapChain;
export import :Adapter;
export import :Streamline;
export import :DLSS;
export import :DLSSRR;

export import :Shader;
export import :TextureData;

export import :FrameManager;
export import :PipelineState;
export import :PipelineReload;
export import :CommandList;
export import :CommandListRecorder;

export import :Raytracing;

export import :VirtualBuffer;

export import :SIG;
export import :RT;
export import :Slots;
export import :PSO;
export import :RTX;

export import :SlotID;
export import :UsedSlots;
export import :Generated.Binding;

export import :API.IndirectCommand;

	export import :Debug;
	export import :Concepts;

import Core;

export namespace HAL
{
	void init();
}
