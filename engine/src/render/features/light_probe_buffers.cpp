#include "render/features/light_probe_buffers.h"

#include "ne/interop/light_probes.h"

#include <algorithm>
#include <bit>
#include <vector>

namespace ne::render::features
{
    namespace
    {
        constexpr u64 probe_bytes = shader::light_probe_stride;
    }

    result<bool> light_probe_buffers::ensure_probes( u32 slot_count )
    {
        if( m_probes && m_slots == slot_count )
        {
            return false;
        }
        auto created = m_device.create_buffer( { .size = u64{ slot_count } * light_probe_brick_probes * probe_bytes,
                                                 .usage = rhi::buffer_usage::shader_resource | rhi::buffer_usage::unordered_access,
                                                 .debug_name = "ne.light_probes" } );
        if( !created )
        {
            return created.error();
        }
        m_probes = rhi::unique_buffer( m_device, created.value() );
        m_slots = slot_count;
        return true;
    }

    result<void> light_probe_buffers::ensure_index( std::size_t size )
    {
        if( m_index && m_index_capacity >= size )
        {
            return {};
        }
        const u64 capacity = std::max<u64>( std::bit_ceil( std::max<u64>( size, 4096 ) ), m_index_capacity );
        auto created = m_device.create_buffer( { .size = capacity, .usage = rhi::buffer_usage::shader_resource, .debug_name = "ne.light_probes.index" } );
        if( !created )
        {
            return created.error();
        }
        m_index = rhi::unique_buffer( m_device, created.value() );
        m_index_capacity = capacity;
        m_index_fresh = true;
        return {};
    }

    light_probe_buffers::imported light_probe_buffers::add_upload( render_graph& graph, const light_probe_planner& planner )
    {
        struct index_copy
        {
            u32 offset = 0;
            std::vector<std::byte> bytes;
        };
        std::vector<index_copy> index_copies;
        const std::span<const std::byte> index = planner.index();
        if( m_index_fresh || planner.index_rewrite() )
        {
            index_copies.push_back( { 0, std::vector<std::byte>( index.begin(), index.end() ) } );
            m_index_fresh = false;
        }
        else
        {
            for( const light_probe_index_write& w : planner.index_writes() )
            {
                const auto begin = index.begin() + w.offset;
                index_copies.push_back( { w.offset, std::vector<std::byte>( begin, begin + w.size ) } );
            }
        }
        std::vector<light_probe_upload> uploads( planner.uploads().begin(), planner.uploads().end() );
        const bool has_uploads = !uploads.empty();
        const bool has_index = !index_copies.empty();
        const imported in{ .probes = graph.import_buffer( "light_probes", m_probes.get() ), .index = graph.import_buffer( "light_probe_index", m_index.get() ) };

        struct upload_data
        {
            rg_buffer index;
            rg_buffer probes;
        };
        const upload_data& upload = graph.add_pass<upload_data>(
            "light_probes.upload", queue_type::graphics,
            [ & ]( rg_builder& builder, upload_data& d ) {
                if( has_index )
                {
                    d.index = builder.write( in.index, rg_access::copy_dest );
                }
                if( has_uploads )
                {
                    d.probes = builder.write( in.probes, rg_access::copy_dest );
                }
                builder.side_effect();   // どちらのバッファもグラフの外で残る
            },
            [ index_copies = std::move( index_copies ), uploads = std::move( uploads ) ]( const upload_data& d, rg_context& context ) {
                rhi::command_context& commands = context.commands();
                for( const index_copy& c : index_copies )
                {
                    commands.update_buffer( context.buffer( d.index ), c.offset, c.bytes );
                }
                for( const light_probe_upload& u : uploads )
                {
                    commands.update_buffer( context.buffer( d.probes ), u.first_probe * probe_bytes, u.bytes );
                }
            } );
        return { .probes = upload.probes ? upload.probes : in.probes, .index = upload.index ? upload.index : in.index };
    }
}
