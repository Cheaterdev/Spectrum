module HAL:API.CommandList;

import :Device;
import :CommandAllocator;
import :Resource.Buffer;
import d3d12;
import Core;

namespace HAL
{
    namespace API
    {
        // Mirrors the D3D12 debug layer's own subresource-extent check
        // (validation error #858) on the CPU side, before the call, so a DEV
        // build ASSERTs and __debugbreak()s here with a real call stack
        // instead of only failing later inside ExecuteCommandLists.
        static void assert_copy_fits_subresource(ID3D12Resource* native, uint sub_resource, ivec3 offset, ivec3 box)
        {
            auto native_desc = native->GetDesc();
            uint mip_levels = native_desc.MipLevels ? native_desc.MipLevels : 1;
            uint mip_slice = sub_resource % mip_levels;
            uint dst_w = ((uint)native_desc.Width >> mip_slice) ? ((uint)native_desc.Width >> mip_slice) : 1u;
            uint dst_h = (native_desc.Height >> mip_slice) ? (native_desc.Height >> mip_slice) : 1u;
            uint dst_d = (native_desc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D)
                ? (((uint)native_desc.DepthOrArraySize >> mip_slice) ? ((uint)native_desc.DepthOrArraySize >> mip_slice) : 1u)
                : 1u;

            bool fits = (uint)offset.x + (uint)box.x <= dst_w
                     && (uint)offset.y + (uint)box.y <= dst_h
                     && (uint)offset.z + (uint)box.z <= dst_d;

            ASSERT(fits);
        }

        void CommandList::create(CommandListType type, Device& device)
        {
            this->type = type;
            this->device = &device;
        }

        void CommandList::begin(HAL::CommandAllocator& allocator)
        {
            if (!command_list)
            {
                TEST(*device, device->get_native_device()->CreateCommandList(0, to_native(type), allocator.command_allocator.Get(), nullptr, IID_PPV_ARGS(&command_list)));
            }
            else
            {
                TEST(*device, command_list->Reset(allocator.command_allocator.Get(), nullptr));
            }

            native_topology = D3D_PRIMITIVE_TOPOLOGY_UNDEFINED;
        }

        void CommandList::end()
        {
            command_list->Close();
        }

        void CommandList::discard(const HAL::Resource* resource)
        {
            command_list->DiscardResource(resource->native_resource.Get(), nullptr);
        }

        void CommandList::global_barrier()
        {
            // ACCESS_COMMON (== 0) means "every access compatible with the
            // queue", so this waits for all prior work and makes all of it
            // visible to all of what follows. SYNC_ALL is legal on every queue
            // type, COPY included.
            //
            // Deliberately GLOBAL and not a per-resource barrier: it carries no
            // layout, so it cannot disagree with what the tracking believes any
            // resource's layout is. That is what makes it safe to drop in
            // anywhere without perturbing compile_transitions.
            D3D12_GLOBAL_BARRIER barrier{};
            barrier.SyncBefore   = D3D12_BARRIER_SYNC_ALL;
            barrier.SyncAfter    = D3D12_BARRIER_SYNC_ALL;
            barrier.AccessBefore = D3D12_BARRIER_ACCESS_COMMON;
            barrier.AccessAfter  = D3D12_BARRIER_ACCESS_COMMON;

            D3D12_BARRIER_GROUP group{};
            group.Type            = D3D12_BARRIER_TYPE_GLOBAL;
            group.NumBarriers     = 1;
            group.pGlobalBarriers = &barrier;

            command_list->Barrier(1, &group);
        }

        static D3D12_CPU_DESCRIPTOR_HANDLE native_cpu(const Handle& h) { return { h.get_cpu().ptr }; }
        static D3D12_GPU_DESCRIPTOR_HANDLE native_gpu(const Handle& h) { return { h.get_gpu().ptr }; }

        void CommandList::clear_uav(const Handles::UAV& h, vec4 clear_color)
        {
            auto v = h.get_resource_info().view;
            auto uav = std::get<HAL::Views::UnorderedAccess>(v);

            if (Debug::check_errors)
            {
                if (uav.resource->get_desc().is_buffer())
                {
                    auto buffer = std::get<HAL::Views::UnorderedAccess::Buffer>(uav.view);
                    ASSERT(buffer.structure_byte_stride == 0);
                }
            }

            auto dx_resource = uav.resource->native_resource.Get();
            command_list->ClearUnorderedAccessViewFloat(native_gpu(h), native_cpu(h), dx_resource, reinterpret_cast<float*>(clear_color.data()), 0, nullptr);
        }

        void CommandList::clear_uav_uint(const Handles::UAV& h, uint4 clear_color)
        {
            auto v = h.get_resource_info().view;
            auto uav = std::get<HAL::Views::UnorderedAccess>(v);

            if (Debug::check_errors)
            {
                if (uav.resource->get_desc().is_buffer())
                {
                    auto buffer = std::get<HAL::Views::UnorderedAccess::Buffer>(uav.view);
                    ASSERT(buffer.structure_byte_stride == 0);
                }
            }

            auto dx_resource = uav.resource->native_resource.Get();
            command_list->ClearUnorderedAccessViewUint(native_gpu(h), native_cpu(h), dx_resource, reinterpret_cast<uint*>(clear_color.data()), 0, nullptr);
        }

        void CommandList::clear_rtv(const Handles::RTV& h, vec4 clear_color)
        {
            command_list->ClearRenderTargetView(native_cpu(h), clear_color.data(), 0, nullptr);
        }

        void CommandList::clear_stencil(const Handles::DSV& dsv, uint8 stencil)
        {
            command_list->ClearDepthStencilView(native_cpu(dsv), D3D12_CLEAR_FLAG_STENCIL, 0, stencil, 0, nullptr);
        }

        void CommandList::clear_depth(const Handles::DSV& dsv, float depth)
        {
            command_list->ClearDepthStencilView(native_cpu(dsv), D3D12_CLEAR_FLAG_DEPTH, depth, 0, 0, nullptr);
        }

        void CommandList::clear_depth_rects(const Handles::DSV& dsv, float depth, std::vector<sizer_long> rects)
        {
            command_list->ClearDepthStencilView(native_cpu(dsv), D3D12_CLEAR_FLAG_DEPTH, depth, 0,
                static_cast<uint>(rects.size()), reinterpret_cast<const D3D12_RECT*>(rects.data()));
        }

        void CommandList::clear_depth_stencil(const Handles::DSV& dsv, bool depth, bool stencil, float fdepth, uint8 fstencil)
        {
            command_list->ClearDepthStencilView(native_cpu(dsv), D3D12_CLEAR_FLAGS((depth * D3D12_CLEAR_FLAG_DEPTH) | (stencil * D3D12_CLEAR_FLAG_STENCIL)), fdepth, fstencil, 0, nullptr);
        }

        void CommandList::set_topology(HAL::PrimitiveTopologyType topology, HAL::PrimitiveTopologyFeed feed_type, bool adjusted, uint controlpoints)
        {
            auto native = to_native(topology, feed_type, adjusted, controlpoints);
            if (this->native_topology != native)
                command_list->IASetPrimitiveTopology(native);

            this->native_topology = native;
        }

        void CommandList::set_stencil_ref(uint ref)
        {
            command_list->OMSetStencilRef(ref);
        }

        void CommandList::set_name(std::wstring_view name)
        {
            command_list->SetName(name.data());
        }

        void CommandList::set_descriptor_heaps(DescriptorHeap* cbv, DescriptorHeap* sampler)
        {
            std::array<ID3D12DescriptorHeap*, 2> heaps;

            heaps[0] = sampler ? sampler->get_dx() : nullptr;
            heaps[1] = cbv ? cbv->get_dx() : nullptr;
            command_list->SetDescriptorHeaps(2, heaps.data());
        }

        void CommandList::insert_time(const QueryHandle& handle, uint offset)
        {
            command_list->EndQuery(handle.get_heap()->get_native().Get(), D3D12_QUERY_TYPE_TIMESTAMP, static_cast<uint>(handle.get_offset()) + offset);
        }

        void CommandList::resolve_times(const QueryHeap* query_heap, uint32_t num_queries, ResourceAddress destination)
        {
            command_list->ResolveQueryData(query_heap->get_native().Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, num_queries, destination.resource->get_dx(), destination.resource_offset);
        }

        void CommandList::set_graphics_signature(const HAL::RootSignature::ptr& s)
        {
            command_list->SetGraphicsRootSignature(s->get_native().Get());
        }

        void CommandList::set_compute_signature(const HAL::RootSignature::ptr& s)
        {
            command_list->SetComputeRootSignature(s->get_native().Get());
        }

        void CommandList::draw(uint vertex_count, uint vertex_offset, uint instance_count, uint instance_offset)
        {
            command_list->DrawInstanced(vertex_count, instance_count, vertex_offset, instance_offset);
        }

        void CommandList::draw_indexed(uint index_count, uint index_offset, uint vertex_offset, uint instance_count, uint instance_offset)
        {
            command_list->DrawIndexedInstanced(index_count, instance_count, index_offset, vertex_offset, instance_offset);
        }

        void CommandList::set_index_buffer(HAL::Views::IndexBuffer index)
        {
            D3D12_INDEX_BUFFER_VIEW native;
            native.SizeInBytes = index.resource ? uint(index.size_in_bytes) : 0u;
            native.Format = ::to_native(index.format);
            native.BufferLocation = index.resource ? to_native(index.resource->get_resource_address().offset(index.offset_in_bytes)) : 0;
            command_list->IASetIndexBuffer(&native);
        }

        void CommandList::graphics_set_const_buffer(uint i, const ResourceAddress& adress)
        {
            command_list->SetGraphicsRootConstantBufferView(i, to_native(adress));
        }

        void CommandList::compute_set_const_buffer(uint i, const ResourceAddress& adress)
        {
            command_list->SetComputeRootConstantBufferView(i, to_native(adress));
        }

        void CommandList::graphics_set_constant(uint i, uint offset, uint value)
        {
            command_list->SetGraphicsRoot32BitConstant(i, value, offset);
        }

        void CommandList::compute_set_constant(uint i, uint offset, uint value)
        {
            command_list->SetComputeRoot32BitConstant(i, value, offset);
        }

        void CommandList::dispatch_mesh(ivec3 v)
        {
            command_list->DispatchMesh(v.x, v.y, v.z);
        }

        void CommandList::dispatch(ivec3 v)
        {
            command_list->Dispatch(v.x, v.y, v.z);
        }

        void CommandList::set_scissors(sizer_long rect)
        {
            command_list->RSSetScissorRects(1, reinterpret_cast<D3D12_RECT*>(&rect));
        }

        void CommandList::set_scissors(std::vector<sizer_long> rects)
        {
            // D3D12 always requires NumScissorRects == NumViewports (there is
            // no rasterizer ScissorEnable toggle in D3D12, unlike D3D11) -- a
            // multi-viewport draw with only 1 scissor rect bound silently
            // discards every primitive outside viewport 0.
            command_list->RSSetScissorRects(static_cast<uint>(rects.size()), reinterpret_cast<D3D12_RECT*>(rects.data()));
        }

        void CommandList::set_viewports(std::vector<Viewport> viewports)
        {
            std::vector<D3D12_VIEWPORT> vps(viewports.size());

            for (uint i = 0; i < vps.size(); i++)
            {
                vps[i] = to_native(viewports[i]);
            }
            command_list->RSSetViewports(static_cast<uint>(vps.size()), vps.data());
        }

        void CommandList::copy_resource(HAL::Resource* dest, HAL::Resource* source)
        {
            command_list->CopyResource(dest->get_dx(), source->get_dx());
        }

        void CommandList::copy_buffer(HAL::Resource* _dest, uint64 dest_offset, HAL::Resource* _source, uint64 source_offset, uint64 size)
        {
            auto dest   = static_cast<HAL::Buffer*>(_dest);
            auto source = static_cast<HAL::Buffer*>(_source);

            if constexpr (Debug::check_errors)
            {
                auto source_size = source->get_size();
                auto dest_size   = dest->get_size();

                ASSERT(dest_offset + size <= dest_size);
                ASSERT(source_offset + size <= source_size);
            }
            command_list->CopyBufferRegion(dest->get_dx(), dest_offset, source->get_dx(), source_offset, size);
        }

        void CommandList::set_pipeline(std::shared_ptr<TrackedPipeline> pipeline)
        {
            auto pso = pipeline->get_native();
            if (pso)
                command_list->SetPipelineState(pso.Get());
            else
            {
                auto state = pipeline->get_native_state();
                command_list->SetPipelineState1(state.Get());
            }
        }

        void CommandList::execute_indirect(const IndirectCommand& command_types, uint max_commands, Resource* command_buffer, uint64 command_offset, Resource* counter_buffer, uint64 counter_offset)
        {
            command_list->ExecuteIndirect(
                command_types.command_signature.Get(),
                max_commands,
                command_buffer ? command_buffer->get_dx() : nullptr,
                command_offset,
                counter_buffer ? counter_buffer->get_dx() : nullptr,
                counter_offset);
        }

        void CommandList::set_rtv(int c, Handles::RTV rt, Handles::DSV h)
        {
            CD3DX12_CPU_DESCRIPTOR_HANDLE rtv;
            CD3DX12_CPU_DESCRIPTOR_HANDLE dsv;
            CD3DX12_CPU_DESCRIPTOR_HANDLE* dsv_ptr = nullptr;
            CD3DX12_CPU_DESCRIPTOR_HANDLE* rtv_ptr = nullptr;

            if (rt.is_valid())
            {
                rtv = native_cpu(rt);
                rtv_ptr = &rtv;
            }

            if (h.is_valid())
            {
                dsv = native_cpu(h);
                dsv_ptr = &dsv;
            }

            command_list->OMSetRenderTargets(c, rtv_ptr, true, dsv_ptr);
        }

        void CommandList::start_event(std::wstring_view str)
        {
            //if constexpr (HAL::Debug::run_for_pix) PIXBeginEvent(command_list.Get(), 0, str.data());
        }

        void CommandList::end_event()
        {
            //if constexpr (HAL::Debug::run_for_pix) PIXEndEvent(command_list.Get());
        }

        void CommandList::build_ras(const HAL::RaytracingBuildDescStructure& build_desc, const HAL::RaytracingBuildDescBottomInputs& bottom)
        {
            auto _bottom = to_native(bottom);
            D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC desc = {};

            desc.DestAccelerationStructureData    = to_native(build_desc.dest_acceleration_structure_data);
            desc.SourceAccelerationStructureData  = to_native(build_desc.source_acceleration_structure_data);
            desc.ScratchAccelerationStructureData = to_native(build_desc.scratch_acceleration_structure_data);
            desc.Inputs = _bottom;

            command_list->BuildRaytracingAccelerationStructure(&desc, 0, nullptr);
        }

        void CommandList::build_ras(const HAL::RaytracingBuildDescStructure& build_desc, const HAL::RaytracingBuildDescTopInputs& top)
        {
            D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC desc = {};

            desc.DestAccelerationStructureData    = to_native(build_desc.dest_acceleration_structure_data);
            desc.SourceAccelerationStructureData  = to_native(build_desc.source_acceleration_structure_data);
            desc.ScratchAccelerationStructureData = to_native(build_desc.scratch_acceleration_structure_data);
            desc.Inputs = to_native(top);

            command_list->BuildRaytracingAccelerationStructure(&desc, 0, nullptr);
        }

        void CommandList::copy_texture(const Resource::ptr& dest, int dest_subres, const Resource::ptr& source, int source_subres)
        {
            // Full-subresource copy (implicit box = the whole source subresource),
            // so what must fit is that same extent inside the destination subresource.
            {
                auto src_native = source->get_dx();
                auto src_desc = src_native->GetDesc();
                uint src_mip_levels = src_desc.MipLevels ? src_desc.MipLevels : 1;
                uint src_mip_slice = (uint)source_subres % src_mip_levels;
                ivec3 src_size(
                    (int)(((uint)src_desc.Width >> src_mip_slice) ? ((uint)src_desc.Width >> src_mip_slice) : 1u),
                    (int)((src_desc.Height >> src_mip_slice) ? (src_desc.Height >> src_mip_slice) : 1u),
                    (int)((src_desc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D)
                        ? (((uint)src_desc.DepthOrArraySize >> src_mip_slice) ? ((uint)src_desc.DepthOrArraySize >> src_mip_slice) : 1u)
                        : 1u));
                assert_copy_fits_subresource(dest->get_dx(), (uint)dest_subres, ivec3(0, 0, 0), src_size);
            }

            CD3DX12_TEXTURE_COPY_LOCATION dst(dest->get_dx(), dest_subres);
            CD3DX12_TEXTURE_COPY_LOCATION src(source->get_dx(), source_subres);
            command_list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        }

        void CommandList::copy_texture(const Resource::ptr& to, ivec3 to_pos, const Resource::ptr& from, ivec3 from_pos, ivec3 size)
        {
            assert_copy_fits_subresource(to->get_dx(), 0, to_pos, size);

            CD3DX12_TEXTURE_COPY_LOCATION dst(to->get_dx(), 0);
            CD3DX12_TEXTURE_COPY_LOCATION src(from->get_dx(), 0);

            D3D12_BOX box;
            box.left   = from_pos.x;
            box.top    = from_pos.y;
            box.front  = from_pos.z;
            box.right  = from_pos.x + size.x;
            box.bottom = from_pos.y + size.y;
            box.back   = from_pos.z + size.z;
            command_list->CopyTextureRegion(&dst, to_pos.x, to_pos.y, to_pos.z, &src, &box);
        }

        void CommandList::update_texture(HAL::Resource* resource, ivec3 offset, ivec3 box, uint sub_resource, ResourceAddress address, TextureFootprint layout)
        {
            auto buffer_desc = address.resource->get_desc().as_buffer();
            // rows_count, not box.y: block-compressed formats have box.y / 4 rows
            auto size = static_cast<uint64>(box.z) * layout.rows_count * layout.row_stride;

            ASSERT(address.resource_offset + size <= buffer_desc.size_in_bytes);
            ASSERT(box.z > 0);

            assert_copy_fits_subresource(resource->get_dx(), sub_resource, offset, box);

            CD3DX12_TEXTURE_COPY_LOCATION dst(resource->get_dx(), sub_resource);
            CD3DX12_TEXTURE_COPY_LOCATION src;
            src.pResource                         = address.resource->get_dx();
            src.Type                              = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            src.PlacedFootprint.Offset            = address.resource_offset;
            src.PlacedFootprint.Footprint.Width   = box.x;
            src.PlacedFootprint.Footprint.Height  = box.y;
            src.PlacedFootprint.Footprint.Depth   = box.z;
            src.PlacedFootprint.Footprint.RowPitch = layout.row_stride;
            src.PlacedFootprint.Footprint.Format  = ::to_native(layout.format.to_srv());
            command_list->CopyTextureRegion(&dst, offset.x, offset.y, offset.z, &src, nullptr);
        }

        void CommandList::read_texture(const HAL::Resource* resource, ivec3 offset, ivec3 box, uint sub_resource, ResourceAddress target, TextureFootprint layout)
        {
            CD3DX12_TEXTURE_COPY_LOCATION source(resource->get_dx(), sub_resource);
            CD3DX12_TEXTURE_COPY_LOCATION dest;
            if (box.z == 0) box.z = 1;
            if (box.y == 0) box.y = 1;

            assert_copy_fits_subresource(resource->get_dx(), sub_resource, offset, box);

            dest.pResource                         = target.resource->get_dx();
            dest.Type                              = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            dest.PlacedFootprint.Offset            = target.resource_offset;
            dest.PlacedFootprint.Footprint.Width   = box.x;
            dest.PlacedFootprint.Footprint.Height  = box.y;
            dest.PlacedFootprint.Footprint.Depth   = box.z;
            dest.PlacedFootprint.Footprint.RowPitch = static_cast<uint>(layout.row_stride);
            dest.PlacedFootprint.Footprint.Format  = ::to_native(layout.format.to_srv());

            D3D12_BOX src_box = { (uint)offset.x, (uint)offset.y, (uint)offset.z,
                                  (uint)(offset.x + box.x), (uint)(offset.y + box.y), (uint)(offset.z + box.z) };
            command_list->CopyTextureRegion(&dest, 0, 0, 0, &source, &src_box);
        }

        void CommandList::read_tiles(const HAL::Resource* resource, uint3 first_tile, uint3 tile_count, uint sub_resource, ResourceAddress target)
        {
            D3D12_TILED_RESOURCE_COORDINATE start = {};
            start.X = first_tile.x;
            start.Y = first_tile.y;
            start.Z = first_tile.z;
            start.Subresource = sub_resource;

            D3D12_TILE_REGION_SIZE region = {};
            region.NumTiles = tile_count.x * tile_count.y * tile_count.z;
            region.UseBox = true;
            region.Width = tile_count.x;
            region.Height = static_cast<uint16>(tile_count.y);
            region.Depth = static_cast<uint16>(tile_count.z);

            command_list->CopyTiles(resource->get_dx(), &start, &region, target.resource->get_dx(), target.resource_offset,
                D3D12_TILE_COPY_FLAG_SWIZZLED_TILED_RESOURCE_TO_LINEAR_BUFFER);
        }

        void CommandList::write_tiles(const HAL::Resource* resource, uint3 first_tile, uint3 tile_count, uint sub_resource, ResourceAddress source)
        {
            D3D12_TILED_RESOURCE_COORDINATE start = {};
            start.X = first_tile.x;
            start.Y = first_tile.y;
            start.Z = first_tile.z;
            start.Subresource = sub_resource;

            D3D12_TILE_REGION_SIZE region = {};
            region.NumTiles = tile_count.x * tile_count.y * tile_count.z;
            region.UseBox = true;
            region.Width = tile_count.x;
            region.Height = static_cast<uint16>(tile_count.y);
            region.Depth = static_cast<uint16>(tile_count.z);

            command_list->CopyTiles(resource->get_dx(), &start, &region, source.resource->get_dx(), source.resource_offset,
                D3D12_TILE_COPY_FLAG_LINEAR_BUFFER_TO_SWIZZLED_TILED_RESOURCE);
        }

        void CommandList::dispatch_rays(uint hit_size, uint miss_size, uint raygen_sige, ivec3 size, HAL::ResourceAddress hit_buffer, uint hit_count, HAL::ResourceAddress miss_buffer, uint miss_count, HAL::ResourceAddress raygen_buffer)
        {
            D3D12_DISPATCH_RAYS_DESC dispatch_desc = {};
            dispatch_desc.HitGroupTable.StartAddress   = to_native(hit_buffer);
            dispatch_desc.HitGroupTable.SizeInBytes    = hit_size * hit_count;
            dispatch_desc.HitGroupTable.StrideInBytes  = hit_size;

            dispatch_desc.MissShaderTable.StartAddress  = to_native(miss_buffer);
            dispatch_desc.MissShaderTable.SizeInBytes   = miss_size * miss_count;
            dispatch_desc.MissShaderTable.StrideInBytes = miss_size;

            dispatch_desc.RayGenerationShaderRecord.StartAddress = to_native(raygen_buffer);
            dispatch_desc.RayGenerationShaderRecord.SizeInBytes  = raygen_sige;
            dispatch_desc.Width  = size.x;
            dispatch_desc.Height = size.y;
            dispatch_desc.Depth  = size.z;

            command_list->DispatchRays(&dispatch_desc);
        }

        void CommandList::transitions(const HAL::Barriers& _barriers)
        {
            auto& barriers = _barriers.get_barriers();
            if (barriers.empty()) return;

            // Exact sizes, counted as the barriers were recorded -- so neither
            // array ever grows mid-fill, and after the first few frames the
            // reserve is a no-op because the capacity is already there.
            auto& textures = scratch_textures;
            auto& buffers  = scratch_buffers;

            textures.clear();
            buffers.clear();
            textures.reserve(_barriers.get_texture_count());
            buffers.reserve(_barriers.get_buffer_count());

            for (auto& e : barriers)
            {
                if (e.resource->get_desc().is_buffer())
                {
                    D3D12_BUFFER_BARRIER barrier;

                    barrier.SyncBefore   = to_native(e.before.get_operation());
                    barrier.SyncAfter    = to_native(e.after.get_operation());
                    barrier.AccessBefore = to_native(e.before.get_access());
                    barrier.AccessAfter  = to_native(e.after.get_access());
                    barrier.pResource    = e.resource->get_dx();
                    barrier.Offset       = 0;
                    barrier.Size         = e.resource->get_desc().as_buffer().size_in_bytes;

                    buffers.emplace_back(barrier);
                }

                else if (e.resource->get_desc().is_texture())
                {
                    D3D12_TEXTURE_BARRIER barrier;

                    barrier.SyncBefore   = to_native(e.before.get_operation());
                    barrier.SyncAfter    = to_native(e.after.get_operation());
                    barrier.AccessBefore = to_native(e.before.get_access());
                    barrier.AccessAfter  = to_native(e.after.get_access());
                    barrier.LayoutBefore = to_native(e.before.get_layout());
                    barrier.LayoutAfter  = to_native(e.after.get_layout());
                    barrier.pResource    = e.resource->get_dx();

                    if (e.range.is_all())
                    {
                        // Single barrier covering every subresource. D3D12 uses
                        // IndexOrFirstMipLevel == 0xffffffff (== all_subresources)
                        // as the "all subresources" sentinel; the other range
                        // fields are then ignored. The uniform-state fast path
                        // emits this instead of one barrier per mip/array/plane.
                        barrier.Subresources.IndexOrFirstMipLevel = 0xffffffff;
                        barrier.Subresources.NumMipLevels         = 0;
                        barrier.Subresources.FirstArraySlice      = 0;
                        barrier.Subresources.NumArraySlices       = 0;
                        barrier.Subresources.FirstPlane           = 0;
                        barrier.Subresources.NumPlanes            = 0;
                    }
                    else
                    {
                        // Straight copy: SubresRange holds exactly these six fields,
                        // so a run of subresources merged at record time reaches the
                        // API as one barrier instead of one per subresource.
                        barrier.Subresources.IndexOrFirstMipLevel = e.range.first_mip;
                        barrier.Subresources.NumMipLevels         = e.range.num_mips;
                        barrier.Subresources.FirstArraySlice      = e.range.first_slice;
                        barrier.Subresources.NumArraySlices       = e.range.num_slices;
                        barrier.Subresources.FirstPlane           = e.range.first_plane;
                        barrier.Subresources.NumPlanes            = e.range.num_planes;
                    }

                    barrier.Flags = D3D12_TEXTURE_BARRIER_FLAG_NONE;
                    if (check(e.flags & BarrierFlags::Discard))
                        barrier.Flags |= D3D12_TEXTURE_BARRIER_FLAG_DISCARD;

                    textures.emplace_back(barrier);

                    if (e.resource->debug_transitions)
                    {
                        // Name and list first: without them a transition log is
                        // just a wall of states with nothing to correlate against
                        // -- which resource, recorded on which list.
                        //
                        // Layouts as RAW INTEGERS. D3D12_BARRIER_LAYOUT is a
                        // sequential enum (COMMON=0, GENERIC_READ=1,
                        // RENDER_TARGET=2, UNORDERED_ACCESS=3, ...), not a
                        // bitfield, so the flag-style formatter prints
                        // "GENERIC_READ|RENDER_TARGET" for the value 3 and reads
                        // as a completely different layout than it is.
                        Log::get() << "d3d12 trans [" << e.resource->name << "] "
                            << " sync " << barrier.SyncBefore << " -> " << barrier.SyncAfter
                            << " access " << barrier.AccessBefore << " -> " << barrier.AccessAfter
                            << " layout " << uint(barrier.LayoutBefore) << " -> " << uint(barrier.LayoutAfter)
                            << Log::endl;
                    }

                }
            }

            // At most one buffer group and one texture group, so a stack array
            // rather than a vector -- this used to heap-allocate for two
            // entries on every barrier point.
            D3D12_BARRIER_GROUP native[2];
            uint native_count = 0;

            if (!buffers.empty())
            {
                auto& group = native[native_count++];
                group.Type            = D3D12_BARRIER_TYPE_BUFFER;
                group.NumBarriers     = uint(buffers.size());
                group.pBufferBarriers = buffers.data();
            }

            if (!textures.empty())
            {
                auto& group = native[native_count++];
                group.Type             = D3D12_BARRIER_TYPE_TEXTURE;
                group.NumBarriers      = uint(textures.size());
                group.pTextureBarriers = textures.data();
            }

            if (native_count)
                command_list->Barrier(native_count, native);
        }
    }
}
