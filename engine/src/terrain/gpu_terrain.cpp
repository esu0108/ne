#include "ne/terrain/gpu_terrain.h"

#include "ne/core/log.h"
#include "ne/rhi/device.h"

#include <algorithm>

namespace ne::terrain
{
    height_patch copy_patch( const height_field& field, sample_rect rect )
    {
        height_patch patch{ field.clip( rect ), {} };
        patch.samples.reserve( std::size_t( patch.rect.x1 - patch.rect.x0 ) * ( patch.rect.z1 - patch.rect.z0 ) );
        const std::span<const float> heights = field.heights();
        const std::span<const float> surface = field.surface();
        for( u32 z = patch.rect.z0; z < patch.rect.z1; ++z )
        {
            for( u32 x = patch.rect.x0; x < patch.rect.x1; ++x )
            {
                const std::size_t i = std::size_t( z ) * field.samples_x() + x;
                patch.samples.push_back( { heights[ i ], surface[ i ] } );
            }
        }
        return patch;
    }

    std::vector<cell_row> copy_cell_rows( const cell_paint& paint, std::span<const u32> rows )
    {
        std::vector<cell_row> out;
        out.reserve( rows.size() );
        const std::span<const u8> values = paint.values();
        const u32 pitch = paint.row_pitch();
        for( const u32 z : rows )
        {
            if( z < paint.desc().cells_z )
            {
                const auto row = values.subspan( std::size_t( z ) * pitch, pitch );
                out.push_back( { z, std::vector<u8>( row.begin(), row.end() ) } );
            }
        }
        return out;
    }

    void change_log::add( const world_rect& rect )
    {
        m_rects.push_back( rect );
        ++m_next;
        if( m_rects.size() > max_entries )
        {
            m_rects.pop_front();
        }
    }

    void change_log::add_all()
    {
        m_rects.clear();
        ++m_next;
        m_all = m_next;
    }

    bool change_log::since( u64& cursor, std::vector<world_rect>& out ) const
    {
        const u64 first = m_next - m_rects.size();
        const bool all = cursor < m_all || cursor < first;
        if( !all )
        {
            out.insert( out.end(), m_rects.begin() + static_cast<std::ptrdiff_t>( cursor - first ), m_rects.end() );
        }
        cursor = m_next;
        return !all;
    }

    gpu_terrain::gpu_terrain( rhi::device& device )
        : m_device( device ), m_cells( device, "terrain.cells", "ne.terrain.cells", &m_changes ),
          m_covers{ gpu_cell_map( device, "terrain.cover0", "ne.terrain.cover0", &m_changes ), gpu_cell_map( device, "terrain.cover1", "ne.terrain.cover1", &m_changes ),
                    gpu_cell_map( device, "terrain.cover2", "ne.terrain.cover2", &m_changes ), gpu_cell_map( device, "terrain.cover3", "ne.terrain.cover3", &m_changes ),
                    gpu_cell_map( device, "terrain.cover4", "ne.terrain.cover4", &m_changes ), gpu_cell_map( device, "terrain.cover5", "ne.terrain.cover5", &m_changes ) },
          m_canopy( device, "terrain.canopy", "ne.terrain.canopy" )
    {
        static_assert( max_covers == 6 );
    }

    gpu_terrain::~gpu_terrain() = default;

    void gpu_terrain::reset( const height_field_desc& field_desc, std::span<const float> heights, std::span<const float> surface,
                             std::shared_ptr<const lod_tree> new_tree )
    {
        // 高さだけを入れ替える(マスの塗りは reset_cells() で。流れの速さは水面と組なので消す)
        m_heights.reset();
        m_flow.reset();
        m_node_tops.reset();
        m_tree.reset();
        m_sent_tops_tree.reset();
        m_pending.clear();
        m_desc = {};
        m_changes.add_all();
        if( heights.empty() || heights.size() != surface.size() || !new_tree || new_tree->empty() )
        {
            return;
        }
        std::vector<glm::vec2> samples( heights.size() );
        for( std::size_t i = 0; i < samples.size(); ++i )
        {
            samples[ i ] = { heights[ i ], surface[ i ] };
        }
        auto created = m_device.create_buffer( { .size = samples.size() * sizeof( glm::vec2 ), .usage = rhi::buffer_usage::shader_resource,
                                                 .debug_name = "ne.terrain.heights" },
                                               std::as_bytes( std::span( samples ) ) );
        if( !created )
        {
            log_error( "地形の高さのバッファを作成できません: {}", created.error().message );
            return;
        }
        new_tree->copy_tops( m_sent_tops );
        auto tops = m_device.create_buffer(
            { .size = m_sent_tops.size() * sizeof( float ), .usage = rhi::buffer_usage::shader_resource, .debug_name = "ne.terrain.node_tops" },
            std::as_bytes( std::span( m_sent_tops ) ) );
        if( !tops )
        {
            m_device.destroy( created.value() );
            log_error( "地形のノードの高さのバッファを作成できません: {}", tops.error().message );
            return;
        }
        m_heights = rhi::unique_buffer( m_device, created.value() );
        m_node_tops = rhi::unique_buffer( m_device, tops.value() );
        m_desc = field_desc;
        m_tree = std::move( new_tree );
        m_sent_tops_tree = m_tree;
    }

    void gpu_terrain::update( std::vector<height_patch> patches, std::shared_ptr<const lod_tree> new_tree )
    {
        if( empty() )
        {
            return;
        }
        for( height_patch& patch : patches )
        {
            m_pending.push_back( std::move( patch ) );
        }
        if( new_tree && !new_tree->empty() )
        {
            m_tree = std::move( new_tree );
        }
    }

    void gpu_terrain::clear()
    {
        m_changes.add_all();
        m_heights.reset();
        m_flow.reset();
        m_node_tops.reset();
        m_tree.reset();
        m_sent_tops_tree.reset();
        m_pending.clear();
        m_desc = {};
        m_cell_grid = {};
        reset_cells( {}, {} );
        for( u32 i = 0; i < max_covers; ++i )
        {
            reset_cover( i, {}, {} );
        }
        reset_canopy( {}, {} );
    }

    void gpu_terrain::reset_flow( std::span<const glm::vec2> flow )
    {
        m_flow.reset();
        if( empty() || flow.empty() )
        {
            return;
        }
        if( flow.size() != std::size_t( samples_x() ) * samples_z() )
        {
            log_error( "地形の流れの速さの数 {} がサンプルの数 {} × {} と合いません", flow.size(), samples_x(), samples_z() );
            return;
        }
        auto created = m_device.create_buffer(
            { .size = flow.size_bytes(), .usage = rhi::buffer_usage::shader_resource, .debug_name = "ne.terrain.flow" }, std::as_bytes( flow ) );
        if( !created )
        {
            log_error( "地形の流れの速さのバッファを作成できません: {}", created.error().message );
            return;
        }
        m_flow = rhi::unique_buffer( m_device, created.value() );
    }

    render::rg_buffer gpu_terrain::import_flow( render::render_graph& graph )
    {
        return has_flow() ? graph.import_buffer( "terrain.flow", m_flow.get() ) : render::rg_buffer{};
    }

    bool gpu_terrain::has_cover( u32 index ) const noexcept
    {
        return index < max_covers && same_grid( m_covers[ index ] );
    }

    bool gpu_terrain::same_grid( const gpu_cell_map& map ) const noexcept
    {
        const cell_paint_desc& a = m_cell_grid;
        const cell_paint_desc& b = map.desc();
        return !map.empty() && a.cells_x > 0 && a.cells_x == b.cells_x && a.cells_z == b.cells_z && a.cell_size == b.cell_size && a.origin == b.origin;
    }

    void gpu_cell_map::reset( const cell_paint_desc& paint_desc, std::span<const u8> values )
    {
        m_buffer.reset();
        m_pending.clear();
        m_desc = {};
        m_pitch = 0;
        if( m_changes != nullptr )
        {
            m_changes->add_all();
        }
        const u32 pitch = ( paint_desc.cells_x + 3u ) & ~3u;
        if( values.empty() || paint_desc.cells_x == 0 || paint_desc.cells_z == 0 || values.size() != std::size_t( pitch ) * paint_desc.cells_z )
        {
            return;
        }
        auto created = m_device.create_buffer( { .size = values.size(), .usage = rhi::buffer_usage::shader_resource, .debug_name = m_debug_name }, std::as_bytes( values ) );
        if( !created )
        {
            log_error( "地形のマスのバッファ({})を作成できません: {}", m_name, created.error().message );
            return;
        }
        m_buffer = rhi::unique_buffer( m_device, created.value() );
        m_desc = paint_desc;
        m_pitch = pitch;
    }

    void gpu_cell_map::update( std::vector<cell_row> rows )
    {
        if( !m_buffer )
        {
            return;
        }
        for( cell_row& row : rows )
        {
            if( row.z < m_desc.cells_z && row.bytes.size() == m_pitch )
            {
                m_pending.push_back( std::move( row ) );
            }
        }
    }

    render::rg_buffer gpu_cell_map::import( render::render_graph& graph )
    {
        const render::rg_buffer buffer = graph.import_buffer( m_name, m_buffer.get() );
        if( m_pending.empty() )
        {
            return buffer;
        }
        std::vector<cell_row> rows( std::make_move_iterator( m_pending.begin() ), std::make_move_iterator( m_pending.end() ) );
        m_pending.clear();
        if( m_changes != nullptr )
        {
            for( const cell_row& row : rows )
            {
                const float z = m_desc.origin.y + float( row.z ) * m_desc.cell_size;
                m_changes->add( { .min = { m_desc.origin.x, z }, .max = { m_desc.origin.x + float( m_desc.cells_x ) * m_desc.cell_size, z + m_desc.cell_size } } );
            }
        }

        struct upload_data
        {
            render::rg_buffer cells;
        };
        return graph
            .add_pass<upload_data>(
                graph.arena().join( { m_name, ".upload" } ), render::queue_type::graphics,
                [ & ]( render::rg_builder& builder, upload_data& d ) { d.cells = builder.write( buffer, render::rg_access::copy_dest ); },
                [ rows = std::move( rows ), pitch = m_pitch ]( const upload_data& d, render::rg_context& context ) {
                    rhi::command_context& commands = context.commands();
                    const rhi::buffer_handle target = context.buffer( d.cells );
                    for( const cell_row& row : rows )
                    {
                        commands.update_buffer( target, u64( row.z ) * pitch, std::as_bytes( std::span( row.bytes ) ) );
                    }
                } )
            .cells;
    }

    render::rg_buffer gpu_terrain::import_node_tops( render::render_graph& graph )
    {
        const render::rg_buffer buffer = graph.import_buffer( "terrain.node_tops", m_node_tops.get() );
        if( m_sent_tops_tree == m_tree )
        {
            return buffer;
        }
        // 変わった所だけを、続いている分ずつまとめて送る(ノードの数は変わらない)
        struct changed_tops
        {
            std::size_t first = 0;
            std::vector<float> values;
        };
        std::vector<float> tops;
        m_tree->copy_tops( tops );
        NE_ASSERT( tops.size() == m_sent_tops.size() );
        std::vector<changed_tops> changes;
        for( std::size_t i = 0; i < tops.size(); ++i )
        {
            if( tops[ i ] == m_sent_tops[ i ] )
            {
                continue;
            }
            if( changes.empty() || changes.back().first + changes.back().values.size() != i )
            {
                changes.push_back( { i, {} } );
            }
            changes.back().values.push_back( tops[ i ] );
        }
        m_sent_tops = std::move( tops );
        m_sent_tops_tree = m_tree;
        if( changes.empty() )
        {
            return buffer;
        }

        struct upload_data
        {
            render::rg_buffer tops;
        };
        return graph
            .add_pass<upload_data>(
                "terrain.node_tops.upload", render::queue_type::graphics,
                [ & ]( render::rg_builder& builder, upload_data& d ) { d.tops = builder.write( buffer, render::rg_access::copy_dest ); },
                [ changes = std::move( changes ) ]( const upload_data& d, render::rg_context& context ) {
                    const rhi::buffer_handle target = context.buffer( d.tops );
                    for( const changed_tops& c : changes )
                    {
                        context.commands().update_buffer( target, c.first * sizeof( float ), std::as_bytes( std::span( c.values ) ) );
                    }
                } )
            .tops;
    }

    render::rg_buffer gpu_terrain::import( render::render_graph& graph )
    {
        const render::rg_buffer heights = graph.import_buffer( "terrain.heights", m_heights.get() );
        if( m_pending.empty() )
        {
            return heights;
        }
        const std::size_t count = std::min<std::size_t>( m_pending.size(), max_tiles_per_frame );
        std::vector<height_patch> patches( std::make_move_iterator( m_pending.begin() ), std::make_move_iterator( m_pending.begin() + count ) );
        m_pending.erase( m_pending.begin(), m_pending.begin() + count );
        for( const height_patch& patch : patches )
        {
            m_sent.push_back( patch.rect );
            // サンプルの長方形 [x0, x1) のサンプルが変わった: ワールドの x0 から x1 − 1 まで
            const glm::vec2 low = m_desc.origin + glm::vec2( patch.rect.x0, patch.rect.z0 ) * m_desc.spacing;
            const glm::vec2 high = m_desc.origin + glm::vec2( patch.rect.x1 - 1u, patch.rect.z1 - 1u ) * m_desc.spacing;
            m_changes.add( { .min = low, .max = high } );
        }
        if( m_sent.size() > 1024 )   // 誰も受け取らない(水の計算が無い)ときに増え続けない: 囲む 1 つに
        {
            sample_rect bounds = m_sent.front();
            for( const sample_rect& r : m_sent )
            {
                bounds = { std::min( bounds.x0, r.x0 ), std::min( bounds.z0, r.z0 ), std::max( bounds.x1, r.x1 ), std::max( bounds.z1, r.z1 ) };
            }
            m_sent = { bounds };
        }

        struct upload_data
        {
            render::rg_buffer heights;
        };
        return graph
            .add_pass<upload_data>(
                "terrain.upload", render::queue_type::graphics,
                [ & ]( render::rg_builder& builder, upload_data& d ) { d.heights = builder.write( heights, render::rg_access::copy_dest ); },
                [ patches = std::move( patches ), row_pitch = samples_x() ]( const upload_data& d, render::rg_context& context ) {
                    rhi::command_context& commands = context.commands();
                    const rhi::buffer_handle buffer = context.buffer( d.heights );
                    for( const height_patch& patch : patches )
                    {
                        const u32 width = patch.rect.x1 - patch.rect.x0;
                        for( u32 z = patch.rect.z0; z < patch.rect.z1; ++z )
                        {
                            const std::span<const glm::vec2> row( patch.samples.data() + std::size_t( z - patch.rect.z0 ) * width, width );
                            commands.update_buffer( buffer, ( u64( z ) * row_pitch + patch.rect.x0 ) * sizeof( glm::vec2 ), std::as_bytes( row ) );
                        }
                    }
                } )
            .heights;
    }
}
