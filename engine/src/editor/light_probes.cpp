#include "ne/core/file.h"
#include "ne/editor/light_probes.h"

#include "ne/app/light_probe_module.h"
#include "ne/asset/light_probe_file.h"
#include "ne/core/utf8.h"
#include "ne/scene/components.h"
#include "ne/scene/hierarchy.h"

#include <glm/gtc/packing.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <system_error>

namespace ne::editor
{
    namespace
    {
        // 同じ形のボリューム(数が同じで、大きさと行列の差が 1 mm・1e-3 まで)
        bool same_shape( const asset::light_probe_format::volume_info& a, const asset::light_probe_format::volume_info& b ) noexcept
        {
            constexpr float tolerance = 1e-3f;
            const auto close = []( const float* x, const float* y, std::size_t n ) {
                for( std::size_t i = 0; i < n; ++i )
                {
                    if( !( std::abs( x[ i ] - y[ i ] ) <= tolerance ) )
                    {
                        return false;
                    }
                }
                return true;
            };
            return std::equal( std::begin( a.counts ), std::end( a.counts ), std::begin( b.counts ) ) && close( a.size, b.size, 3 ) && close( a.world, b.world, 16 );
        }
    }

    void light_probe_bake_session::start( app::frame_packet& packet, entt::entity volume )
    {
        m_request = m_next++;
        m_key = entt::to_integral( volume );
        m_done = 0;
        m_total = 0;
        m_result = {};
        packet.parameters.set( render::light_probe_bake{ .request = m_request, .key = m_key } );
    }

    std::optional<result<render::light_probe_volume_values>> light_probe_bake_session::receive( std::span<const app::render_result> rendered )
    {
        if( m_request == 0 )
        {
            return std::nullopt;
        }
        for( const app::render_result& r : rendered )
        {
            const render::light_probe_bake_results* bakes = r.outputs.find<render::light_probe_bake_results>();
            if( !bakes )
            {
                continue;
            }
            for( const render::light_probe_bake_result& b : bakes->results )
            {
                if( b.request != m_request || b.key != m_key )
                {
                    continue;
                }
                if( b.failed )
                {
                    m_request = 0;
                    return make_error( "ライトプローブの全体のベイクを続けられませんでした(ボリュームが無くなったか、形が変わりました)" );
                }
                if( b.values.info.counts[ 0 ] != 0 )
                {
                    m_result.info = b.values.info;
                }
                m_done = b.done;
                m_total = b.total;
                m_result.bricks.insert( m_result.bricks.end(), b.values.bricks.begin(), b.values.bricks.end() );
                if( b.finished )
                {
                    m_request = 0;
                    std::ranges::sort( m_result.bricks, {}, &render::light_probe_brick_values::index );
                    return std::move( m_result );
                }
            }
        }
        return std::nullopt;
    }

    std::vector<std::byte> light_probe_source_file( const render::light_probe_volume_values& values, std::span<const std::byte> previous )
    {
        namespace lpf = asset::light_probe_format;
        // 番号 → 中身(前のファイルの同じ形のもの、その上に values)
        std::map<u32, asset::light_probe_brick_contents> bricks_by_index;
        std::optional<asset::light_probe_file_view> old;
        if( !previous.empty() )
        {
            if( auto view = asset::light_probe_file_view::open( previous ); view && view->is_inline() && same_shape( view->info(), values.info ) )
            {
                old = view.value();
                for( std::size_t i = 0; i < old->bricks().size(); ++i )
                {
                    bricks_by_index[ old->bricks()[ i ].index ] = asset::brick_contents_of( *old, i );
                }
            }
        }
        for( const render::light_probe_brick_values& b : values.bricks )
        {
            bricks_by_index[ b.index ] = { .index = b.index, .probes = b.probes, .statics = b.statics, .lighting = b.lighting };
        }
        std::vector<lpf::brick_entry> entries;
        std::vector<asset::light_probe_brick_contents> contents;
        for( const auto& [ brick_index, c ] : bricks_by_index )
        {
            lpf::brick_entry& e = entries.emplace_back();
            e.index = brick_index;
            if( const std::optional<std::array<glm::vec3, 6>> ambient = render::light_probe_ambient( c.probes ) )
            {
                e.flags |= lpf::brick_ambient;
                for( std::size_t axis = 0; axis < 6; ++axis )
                {
                    const glm::vec3 v = ( *ambient )[ axis ];
                    const std::array<u16, 4> h = { glm::packHalf1x16( v.x ), glm::packHalf1x16( v.y ), glm::packHalf1x16( v.z ), 0 };
                    std::copy( h.begin(), h.end(), e.ambient[ axis ] );
                }
            }
            contents.push_back( c );
        }
        return asset::write_light_probe_file( { .info = values.info, .bricks = entries, .contents = contents, .inline_bricks = true }, guid{} );
    }

    result<void> save_light_probes( const render::light_probe_volume_values& values, const std::filesystem::path& path )
    {
        // 前のファイル(同じ形なら、読み戻していないブリックを残す)
        const std::vector<std::byte> previous = read_binary_file( path ).value_or( std::vector<std::byte>() );
        return write_file_atomically( path, light_probe_source_file( values, previous ) );
    }

    bool draw_light_probe_bounds( const entt::registry& registry, entt::entity entity, scene::debug_draw& debug, float width )
    {
        if( !registry.valid( entity ) || !registry.all_of<scene::light_probe_volume, scene::transform>( entity ) )
        {
            return false;
        }
        const scene::light_probe_volume& volume = registry.get<scene::light_probe_volume>( entity );
        debug.box( scene::world_matrix( registry, entity ), render::light_probe_box_size( volume.size ) * 0.5f,
                   { .color = volume.enabled ? light_probe_volume_color : light_probe_volume_off_color, .depth_test = false, .width = width } );
        return true;
    }

    namespace
    {
        using index_range = std::pair<u32, u32>;   // [first, second]。first > second は空

        bool is_empty( index_range r ) noexcept { return r.first > r.second; }

        // 描くボリュームの格子(プローブの数・セル)と、カメラの位置(ボリュームのローカル)
        struct probe_grid
        {
            glm::mat4 world{ 1.0f };
            glm::vec3 size{ 0.0f };     // ローカル
            glm::uvec3 counts{ 0u };
            glm::vec3 cell{ 0.0f };     // ローカル
            std::optional<glm::vec3> eye;
            glm::vec3 reach{ 0.0f };    // mark_distance のローカルの長さ(軸ごと)

            // 軸ごとに、step ずつ並ぶ last + 1 個の番号のうち、カメラの近くの範囲(ローカルの座標 origin + i × step)。eye が要る
            index_range near_range( int axis, float origin, float step, u32 last ) const
            {
                const float a = ( ( *eye )[ axis ] - reach[ axis ] - origin ) / step;
                const float b = ( ( *eye )[ axis ] + reach[ axis ] - origin ) / step;
                if( !std::isfinite( a ) || !std::isfinite( b ) || b < 0.0f || a > static_cast<float>( last ) )
                {
                    return { 1, 0 };
                }
                return { static_cast<u32>( std::clamp( std::floor( a ), 0.0f, static_cast<float>( last ) ) ),
                         static_cast<u32>( std::clamp( std::ceil( b ), 0.0f, static_cast<float>( last ) ) ) };
            }

            glm::vec3 to_world( const glm::vec3& local ) const { return glm::vec3( world * glm::vec4( local, 1.0f ) ); }
        };

        probe_grid make_probe_grid( const glm::mat4& world, const glm::vec3& size, float spacing, const std::optional<glm::vec3>& camera, float mark_distance )
        {
            probe_grid grid{ .world = world, .size = size, .counts = render::light_probe_counts( world, size, spacing ) };
            grid.cell = size / glm::vec3( grid.counts );
            if( camera && render::light_probe_usable_world( world ) )
            {
                grid.eye = glm::vec3( glm::inverse( world ) * glm::vec4( *camera, 1.0f ) );
                for( int axis = 0; axis < 3; ++axis )
                {
                    grid.reach[ axis ] = mark_distance / std::max( glm::length( glm::vec3( world[ axis ] ) ), 1e-6f );
                }
            }
            return grid;
        }

        // ブリックの境目の格子(軸ごとに境目の面が bricks + 1 枚。端の面はボリュームの枠と重なる)。多すぎればカメラの近くだけ
        void draw_brick_grid( const probe_grid& grid, scene::debug_draw& debug, u32 max_lines, const glm::vec4& color )
        {
            const glm::uvec3 bricks = shader::light_probe_brick_counts( grid.counts );
            const auto boundary = [ & ]( int axis, u32 k ) {
                return ( static_cast<float>( std::min( k * shader::light_probe_brick_size, grid.counts[ axis ] ) ) / static_cast<float>( grid.counts[ axis ] ) - 0.5f ) *
                       grid.size[ axis ];
            };
            const u64 lines = u64{ bricks.x + 1 } * ( bricks.y + 1 ) + u64{ bricks.y + 1 } * ( bricks.z + 1 ) + u64{ bricks.x + 1 } * ( bricks.z + 1 );
            std::array<index_range, 3> range = { index_range{ 0, bricks.x }, { 0, bricks.y }, { 0, bricks.z } };
            if( lines > max_lines )
            {
                if( !grid.eye )
                {
                    return;
                }
                for( int axis = 0; axis < 3; ++axis )
                {
                    const float step = grid.cell[ axis ] * static_cast<float>( shader::light_probe_brick_size );
                    range[ axis ] = grid.near_range( axis, -grid.size[ axis ] * 0.5f, step, bricks[ axis ] );
                }
            }
            u32 drawn = 0;
            const scene::debug_style style{ .color = color, .width = 1.0f };
            for( int axis = 0; axis < 3; ++axis )   // axis の向きの線
            {
                const int u = ( axis + 1 ) % 3;
                const int v = ( axis + 2 ) % 3;
                if( is_empty( range[ axis ] ) || is_empty( range[ u ] ) || is_empty( range[ v ] ) )
                {
                    continue;
                }
                const float from = boundary( axis, range[ axis ].first );
                const float to = boundary( axis, range[ axis ].second );
                for( u32 i = range[ u ].first; i <= range[ u ].second; ++i )
                {
                    for( u32 j = range[ v ].first; j <= range[ v ].second; ++j )
                    {
                        if( drawn++ >= max_lines )
                        {
                            return;
                        }
                        glm::vec3 a( 0.0f );
                        a[ u ] = boundary( u, i );
                        a[ v ] = boundary( v, j );
                        glm::vec3 b = a;
                        a[ axis ] = from;
                        b[ axis ] = to;
                        debug.line( grid.to_world( a ), grid.to_world( b ), style );
                    }
                }
            }
        }

        // プローブの位置の小さな十字(ボリュームの軸の向き。長さはワールドのセルの短い辺の 0.3 倍)。多すぎればカメラの近くだけ
        void draw_probe_marks( const probe_grid& grid, scene::debug_draw& debug, const light_probe_draw_options& options, const glm::vec4& color )
        {
            const u64 count = u64{ grid.counts.x } * grid.counts.y * grid.counts.z;
            const bool all_marks = count <= options.max_marks;
            if( !all_marks && !grid.eye )
            {
                return;
            }
            float shortest = std::numeric_limits<float>::max();
            for( int axis = 0; axis < 3; ++axis )
            {
                shortest = std::min( shortest, glm::length( glm::vec3( grid.world[ axis ] ) ) * grid.cell[ axis ] );
            }
            const float arm = 0.15f * shortest;
            std::array<glm::vec3, 3> axes;
            for( int axis = 0; axis < 3; ++axis )
            {
                const glm::vec3 a( grid.world[ axis ] );
                axes[ axis ] = glm::length( a ) > 0.0f ? glm::normalize( a ) * arm : glm::vec3( 0.0f );
            }
            std::array<index_range, 3> range = { index_range{ 0, grid.counts.x - 1 }, { 0, grid.counts.y - 1 }, { 0, grid.counts.z - 1 } };
            if( !all_marks )
            {
                for( int axis = 0; axis < 3; ++axis )
                {
                    range[ axis ] = grid.near_range( axis, -grid.size[ axis ] * 0.5f + grid.cell[ axis ] * 0.5f, grid.cell[ axis ], grid.counts[ axis ] - 1 );
                }
            }
            if( is_empty( range[ 0 ] ) || is_empty( range[ 1 ] ) || is_empty( range[ 2 ] ) )
            {
                return;
            }
            u32 drawn = 0;
            for( u32 z = range[ 2 ].first; z <= range[ 2 ].second; ++z )
            {
                for( u32 y = range[ 1 ].first; y <= range[ 1 ].second; ++y )
                {
                    for( u32 x = range[ 0 ].first; x <= range[ 0 ].second; ++x )
                    {
                        const glm::vec3 p = render::light_probe_position( grid.world, grid.size, grid.counts, glm::uvec3( x, y, z ) );
                        if( !all_marks && glm::distance( p, *options.camera ) > options.mark_distance )
                        {
                            continue;
                        }
                        if( drawn++ >= options.max_marks )
                        {
                            return;
                        }
                        for( const glm::vec3& d : axes )
                        {
                            debug.line( p - d, p + d, { .color = color, .width = 1.5f } );
                        }
                    }
                }
            }
        }
    }

    bool draw_light_probe_volume( const entt::registry& registry, entt::entity entity, scene::debug_draw& debug, const light_probe_draw_options& options )
    {
        if( !draw_light_probe_bounds( registry, entity, debug, 2.0f ) )   // ボリューム(物の陰でも見える)
        {
            return false;
        }
        const scene::light_probe_volume& volume = registry.get<scene::light_probe_volume>( entity );
        // 間隔は描画と同じく、シーンのすべてのボリュームから決める
        const float spacing = render::light_probe_spacing( app::light_probe_volumes_from( registry ), options.settings );
        const probe_grid grid = make_probe_grid( scene::world_matrix( registry, entity ), render::light_probe_box_size( volume.size ), spacing, options.camera,
                                                 options.mark_distance );
        const glm::vec4 color = volume.enabled ? light_probe_volume_color : light_probe_volume_off_color;
        const glm::vec4 grid_color = volume.enabled ? glm::vec4( 1.0f, 0.55f, 0.15f, 0.6f ) : glm::vec4( 0.5f, 0.5f, 0.5f, 0.4f );

        // 端の半セルの内側(ここから外へ環境光に戻していく)
        const glm::vec3 inner = grid.size * 0.5f - grid.cell * 0.5f;
        if( glm::all( glm::greaterThan( inner, glm::vec3( 0.0f ) ) ) )
        {
            debug.box( grid.world, inner, { .color = color * glm::vec4( 1.0f, 1.0f, 1.0f, 0.35f ), .depth_test = false, .width = 1.0f } );
        }
        draw_brick_grid( grid, debug, options.max_grid_lines, grid_color );
        draw_probe_marks( grid, debug, options, color );
        return true;
    }
}
