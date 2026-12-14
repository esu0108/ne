#include "render/features/light_probe_readback.h"

#include <algorithm>
#include <cstring>
#include <iterator>

namespace ne::render::features
{
    namespace
    {
        namespace lpf = asset::light_probe_format;

        lpf::volume_info info_of( const light_probe_record& record )
        {
            lpf::volume_info info = {};
            for( int axis = 0; axis < 3; ++axis )
            {
                info.counts[ axis ] = record.counts[ axis ];
                info.size[ axis ] = record.size[ axis ];
            }
            std::memcpy( info.world, &record.world[ 0 ][ 0 ], sizeof( info.world ) );
            info.spacing = record.spacing;
            return info;
        }

        light_probe_brick_values brick_of( u32 index, std::span<const lpf::static_signature> accepted, const std::optional<light_probe_lighting>& lighting )
        {
            light_probe_brick_values out;
            out.index = index;
            out.statics.assign( accepted.begin(), accepted.end() );
            if( lighting )
            {
                out.lighting = lighting->to_info();
            }
            return out;
        }

        light_probe_bake_result bake_result_of( const light_probe_bake_status& status )
        {
            return { .request = status.request,
                     .key = status.key,
                     .total = status.total,
                     .done = status.done,
                     .finished = status.finished,
                     .failed = status.failed };
        }
    }

    light_probe_readback_queue::readback_slot& light_probe_readback_queue::current() noexcept
    {
        return m_slots[ m_device.frame_number() % rhi::frames_in_flight ];
    }

    void light_probe_readback_queue::collect( light_probe_planner& planner )
    {
        readback_slot& slot = current();
        if( slot.empty() )
        {
            return;
        }
        const std::byte* data = slot.buffer ? m_device.mapped_data( slot.buffer.get() ) : nullptr;
        for( pending_snapshot& p : slot.snapshots )
        {
            light_probe_snapshot& s = p.snapshot;
            if( !p.offsets.empty() && data == nullptr )
            {
                s.values.reset();   // 読み戻せなかった
            }
            for( std::size_t i = 0; s.values && i < s.values->bricks.size(); ++i )
            {
                const std::byte* begin = data + p.offsets[ i ];
                s.values->bricks[ i ].probes.assign( begin, begin + lpf::brick_bytes );
            }
            m_snapshots.push_back( std::move( s ) );
        }
        for( pending_bake& p : slot.bakes )
        {
            light_probe_bake_result& r = p.baked;
            std::vector<light_probe_brick_values>& bricks = r.values.bricks;
            if( !p.offsets.empty() && data == nullptr )
            {
                r.failed = true;
                r.finished = true;
                bricks.clear();
            }
            std::vector<light_probe_brick_values> finals;
            for( std::size_t i = 0; !r.failed && i < bricks.size(); ++i )
            {
                const std::span<const std::byte> probes( data + p.offsets[ i ], lpf::brick_bytes );
                if( !p.final[ i ] )
                {
                    planner.full_bake().deliver( r.request, r.key, bricks[ i ].index, probes );
                    continue;
                }
                bricks[ i ].probes.assign( probes.begin(), probes.end() );
                finals.push_back( std::move( bricks[ i ] ) );
            }
            bricks = std::move( finals );
            m_bakes.push_back( std::move( r ) );
        }
        for( const pending_eviction& e : slot.evictions )
        {
            planner.store_evicted( e.key, e.brick, data ? std::span<const std::byte>( data + e.offset, lpf::brick_bytes ) : std::span<const std::byte>{} );
        }
        slot.clear();
    }

    void light_probe_readback_queue::report_bake_without_pass( const light_probe_planner& planner )
    {
        const std::optional<light_probe_bake_status> status = planner.full_bake().status();
        if( status && status->finished )
        {
            m_bakes.push_back( bake_result_of( *status ) );
        }
    }

    void light_probe_readback_queue::add_pass( render_graph& graph, rg_buffer probes, const light_probe_planner& planner, u64 request )
    {
        readback_slot& slot = current();
        if( !slot.empty() )
        {
            return;   // 前の要求をまだ読んでいない(起きないはず。collect() が先に読む)
        }
        struct copy_range
        {
            u64 src = 0;
            u64 dst = 0;
        };
        std::vector<copy_range> copies;
        u64 size = 0;
        const auto copy = [ & ]( u32 brick_slot ) {
            copies.push_back( { u64{ brick_slot } * lpf::brick_bytes, size } );
            size += lpf::brick_bytes;
            return size - lpf::brick_bytes;
        };
        if( request != 0 )
        {
            for( const light_probe_record& record : planner.records() )
            {
                pending_snapshot& p = slot.snapshots.emplace_back();
                p.snapshot = { .request = request, .key = record.key };
                if( !planner.complete( record.key ) )
                {
                    continue;   // 終わっていなければブリックは送らない
                }
                p.snapshot.values = light_probe_volume_values{ .info = info_of( record ) };
                for( const light_probe_resident_brick& b : planner.resident( record.key ) )
                {
                    p.snapshot.values->bricks.push_back( brick_of( b.index, b.accepted, b.lighting ) );
                    p.offsets.push_back( copy( b.slot ) );
                }
            }
        }
        if( const std::optional<light_probe_bake_status> status = planner.full_bake().status(); status && ( !planner.full_bake().bricks().empty() || status->finished ) )
        {
            pending_bake& p = slot.bakes.emplace_back();
            p.baked = bake_result_of( *status );
            if( const auto record = std::ranges::find( planner.records(), status->key, &light_probe_record::key ); record != planner.records().end() )
            {
                p.baked.values.info = info_of( *record );
            }
            for( const light_probe_bake_brick& b : planner.full_bake().bricks() )
            {
                p.baked.values.bricks.push_back( brick_of( b.index, b.accepted, b.lighting ) );
                p.offsets.push_back( copy( b.slot ) );
                p.final.push_back( b.final );
            }
        }
        for( const light_probe_eviction& e : planner.evictions() )
        {
            slot.evictions.push_back( { .key = e.key, .brick = e.brick, .offset = copy( e.slot ) } );
        }
        if( size == 0 )
        {
            return;   // コピーするものが無い(collect() は次の同じスロットのフレームに、ブリックの無いまま届ける)
        }
        if( slot.size < size )
        {
            auto created = m_device.create_buffer( { .size = size, .usage = rhi::buffer_usage::none, .memory = rhi::memory_type::readback, .debug_name = "ne.light_probes.readback" } );
            if( !created )
            {
                slot.clear();
                graph.error( created.error().message );
                return;
            }
            slot.buffer = rhi::unique_buffer( m_device, created.value() );
            slot.size = size;
        }
        struct copy_data
        {
            rg_buffer probes;
        };
        graph.add_pass<copy_data>(
            "light_probes.readback", queue_type::graphics,
            [ & ]( rg_builder& builder, copy_data& d ) {
                d.probes = builder.read( probes, rg_access::copy_source );
                builder.side_effect();   // 読み戻し用のバッファはグラフの外
            },
            [ readback = slot.buffer.get(), copies = std::move( copies ) ]( const copy_data& d, rg_context& context ) {
                for( const copy_range& c : copies )
                {
                    context.commands().copy_buffer( readback, c.dst, context.buffer( d.probes ), c.src, lpf::brick_bytes );
                }
            } );
    }

    void light_probe_readback_queue::publish( view_outputs& outputs )
    {
        if( !m_snapshots.empty() )
        {
            std::ranges::move( m_snapshots, std::back_inserter( outputs.get<light_probe_snapshots>().snapshots ) );
            m_snapshots.clear();
        }
        if( !m_bakes.empty() )
        {
            std::ranges::move( m_bakes, std::back_inserter( outputs.get<light_probe_bake_results>().results ) );
            m_bakes.clear();
        }
    }
}
