#include "water_snapshot_reader.h"

#include "ne/core/log.h"
#include "ne/rhi/command_context.h"
#include "ne/rhi/device.h"

#include <algorithm>
#include <cstring>

namespace ne::terrain
{
    namespace
    {
        constexpr u32 cells = water_tiles::tile * water_tiles::tile;
        constexpr u64 tile_bytes = u64( cells ) * 4u;
    }

    water_snapshot_reader::water_snapshot_reader( rhi::device& device, u32 tile_count, float wet_depth )
        : m_device( device ), m_wet_depth( wet_depth ), m_dirty( tile_count, 0 ), m_released( tile_count, 0 )
    {
    }

    void water_snapshot_reader::reset()
    {
        std::ranges::fill( m_dirty, u8( 0 ) );
        std::ranges::fill( m_released, u8( 0 ) );
        m_reset = true;
        m_pending = false;
    }

    void water_snapshot_reader::set_fixed( std::shared_ptr<const std::vector<u32>> bits, float level )
    {
        m_fixed = std::move( bits );
        m_fixed_level = level;
    }

    void water_snapshot_reader::publish( const water_tiles& tiles, const std::byte* data )
    {
        water_snapshot_builder builder( tiles.samples_x(), tiles.samples_z(), m_wet_depth, m_reset ? nullptr : m_snapshot.get() );
        m_reset = false;
        for( std::size_t i = 0; data != nullptr && i < m_tiles.size(); ++i )
        {
            const u32 t = m_tiles[ i ];
            const u32 slot = m_slots[ i ];
            if( tiles.slot( t ) != slot || tiles.generation( slot ) != m_generations[ i ] )
            {
                m_dirty[ t ] = tiles.slot( t ) != water_tiles::no_slot ? 1 : 0;   // 貸し直した: 次の回に読み戻す
                continue;
            }
            std::vector<float> depths( cells );
            std::memcpy( depths.data(), data + i * tile_bytes, tile_bytes );
            builder.set_tile( t, std::move( depths ) );
        }
        for( u32 t = 0; t < u32( m_released.size() ); ++t )
        {
            if( m_released[ t ] )
            {
                m_released[ t ] = 0;
                builder.clear_tile( t );
            }
        }
        builder.set_fixed( m_fixed, m_fixed_level );
        m_snapshot = builder.finish( ++m_version );
    }

    void water_snapshot_reader::collect( const water_tiles& tiles )
    {
        if( !m_pending || m_device.frame_number() < m_frame + rhi::frames_in_flight )
        {
            return;
        }
        m_pending = false;
        publish( tiles, m_device.mapped_data( m_buffer.get() ) );
    }

    bool water_snapshot_reader::plan( const water_tiles& tiles )
    {
        const u64 now = m_device.frame_number();
        if( m_settings.interval == 0 || m_pending || ( m_started && now < m_frame + m_settings.interval ) )
        {
            return false;   // 読み戻している間は m_tiles を変えない(collect が使う)
        }
        m_tiles.clear();
        for( u32 t = 0; t < tiles.tile_count() && m_tiles.size() < m_settings.capacity; ++t )
        {
            if( m_dirty[ t ] && tiles.slot( t ) != water_tiles::no_slot )
            {
                m_tiles.push_back( t );
            }
        }
        if( m_tiles.empty() )
        {
            if( m_reset || std::ranges::any_of( m_released, []( u8 r ) { return r != 0; } ) )
            {
                publish( tiles, nullptr );   // 読み戻すものが無い: すぐ作る
                m_started = true;
                m_frame = now;
            }
            return false;
        }
        if( m_capacity < m_settings.capacity || !m_buffer )
        {
            auto created = m_device.create_buffer( { .size = u64( m_settings.capacity ) * tile_bytes,
                                                     .usage = rhi::buffer_usage::none,
                                                     .memory = rhi::memory_type::readback,
                                                     .debug_name = "ne.shallow_water.snapshot" } );
            if( !created )
            {
                log_error( "浅い水のスナップショットのバッファを作成できません: {}", created.error().message );
                m_buffer = {};
                m_capacity = 0;
                m_tiles.clear();
                return false;
            }
            m_buffer = rhi::unique_buffer( m_device, created.value() );
            m_capacity = m_settings.capacity;
        }
        m_slots.clear();
        m_generations.clear();
        for( const u32 t : m_tiles )
        {
            const u32 slot = tiles.slot( t );
            m_slots.push_back( slot );
            m_generations.push_back( tiles.generation( slot ) );
            m_dirty[ t ] = 0;
        }
        return true;
    }

    void water_snapshot_reader::add_pass( render::render_graph& graph, render::rg_buffer depth )
    {
        m_pending = true;
        m_started = true;
        m_frame = m_device.frame_number();
        struct pass_data
        {
            render::rg_buffer depth;
        };
        graph.add_pass<pass_data>(
            "shallow_water.snapshot", render::queue_type::graphics,
            [ & ]( render::rg_builder& builder, pass_data& d ) {
                d.depth = builder.read( depth, render::rg_access::copy_source );
                builder.side_effect();   // 書き先はグラフの外
            },
            [ target = m_buffer.get(), slot_indices = m_slots ]( const pass_data& d, render::rg_context& context ) {
                for( std::size_t i = 0; i < slot_indices.size(); ++i )
                {
                    context.commands().copy_buffer( target, i * tile_bytes, context.buffer( d.depth ), u64( slot_indices[ i ] ) * tile_bytes, tile_bytes );
                }
            } );
    }
}
