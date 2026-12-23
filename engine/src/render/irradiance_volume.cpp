#include "ne/render/irradiance_volume.h"

#include "ne/asset/irradiance_volume_file.h"
#include "ne/core/log.h"

#include "ne/interop/irradiance_volume.h"

#include <glm/gtc/packing.hpp>
#include <glm/gtc/type_precision.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <unordered_map>

namespace ne::render
{
    namespace ivf = asset::irradiance_volume_format;

    static_assert( ivf::brick_cells == shader::irradiance_brick_cells && ivf::brick_probes == shader::irradiance_brick_probes &&
                       ivf::brick_probe_count == shader::irradiance_brick_probe_count,
                   ".nirvol のブリックの大きさが GPU の並びと合いません" );
    static_assert( ivf::max_levels == shader::irradiance_max_levels && ivf::entry_empty == shader::irradiance_entry_empty &&
                       ivf::entry_node == shader::irradiance_entry_node,
                   ".nirvol の参照の決まりが GPU と合いません" );

    namespace
    {
        // 配置の決まりにそろえた形の値(place_irradiance_volume() と irradiance_volume_matches() が同じ決まりで使う)
        struct normalized_shape
        {
            glm::vec3 size = glm::vec3( 0.0f );
            float coarse_spacing = 0.0f;
            u32 levels = 0;
        };

        normalized_shape normalize( const irradiance_volume_shape& shape ) noexcept
        {
            const float coarse = std::max( shape.coarse_spacing, 0.01f );
            return { .size = glm::max( glm::abs( shape.size ), glm::vec3( 0.01f ) ),
                     .coarse_spacing = coarse,
                     .levels = irradiance_volume_levels( coarse, shape.fine_spacing ) };
        }

        // 分けるかを決める前のブリック
        struct pending_brick
        {
            u32 level = 0;
            glm::uvec3 coord = glm::uvec3( 0 );
            u32 target = 0;                 // 参照を書く所(entry_node のフラグがあれば nodes、無ければ top の位置)
            std::vector<u32> statics;       // かかりうる静的な物(レベル 0 の格子で絞ったもの)
        };

        // 静的な物の範囲をボリュームのローカルの箱にし、surface_distance だけ広げる
        math::box local_box( const math::box& world_box, const glm::mat4& to_local, float distance ) noexcept
        {
            const math::box b = math::transform_box( to_local, world_box );
            return { b.min - glm::vec3( distance ), b.max + glm::vec3( distance ) };
        }
    }

    u32 irradiance_volume_levels( float coarse_spacing, float fine_spacing ) noexcept
    {
        if( !( coarse_spacing > 0.0f ) || !( fine_spacing > 0.0f ) || fine_spacing >= coarse_spacing )
        {
            return 1;
        }
        const float steps = std::round( std::log2( coarse_spacing / fine_spacing ) );
        return std::clamp( 1u + static_cast<u32>( std::max( steps, 0.0f ) ), 1u, ivf::max_levels );
    }

    float irradiance_volume_layout::spacing( u32 level ) const noexcept
    {
        return coarse_spacing / static_cast<float>( 1u << level );
    }

    float irradiance_volume_layout::normal_bias() const noexcept
    {
        return spacing( levels > 0 ? levels - 1 : 0 ) * 0.25f;
    }

    float irradiance_volume_layout::fade_width() const noexcept
    {
        return std::min( coarse_spacing * 0.5f, std::min( size.x, std::min( size.y, size.z ) ) * 0.25f );
    }

    glm::vec3 irradiance_volume_layout::brick_origin( u32 brick ) const noexcept
    {
        const ivf::brick_info& b = bricks[ brick ];
        const float extent = spacing( b.level ) * static_cast<float>( ivf::brick_cells );
        return -0.5f * size + glm::vec3( b.coord[ 0 ], b.coord[ 1 ], b.coord[ 2 ] ) * extent;
    }

    glm::vec3 irradiance_volume_layout::probe_position( u32 brick, u32 probe ) const noexcept
    {
        const glm::uvec3 p( probe % ivf::brick_probes, ( probe / ivf::brick_probes ) % ivf::brick_probes, probe / ( ivf::brick_probes * ivf::brick_probes ) );
        return brick_origin( brick ) + glm::vec3( p ) * spacing( bricks[ brick ].level );
    }

    std::optional<irradiance_volume_layout::hit> irradiance_volume_layout::find( glm::vec3 local ) const noexcept
    {
        if( levels == 0 || top.empty() )
        {
            return std::nullopt;
        }
        const glm::vec3 from_corner = local + 0.5f * size;
        if( glm::any( glm::lessThan( from_corner, glm::vec3( 0.0f ) ) ) || glm::any( glm::greaterThan( from_corner, size ) ) )
        {
            return std::nullopt;
        }
        float extent = coarse_spacing * static_cast<float>( ivf::brick_cells );
        const glm::uvec3 cell = glm::min( glm::uvec3( from_corner / extent ), top_counts - 1u );
        u32 entry = top[ cell.x + top_counts.x * ( cell.y + top_counts.y * cell.z ) ];
        glm::uvec3 coord = cell;
        for( u32 level = 1; level < levels && entry != ivf::entry_empty && ( entry & ivf::entry_node ) != 0; ++level )
        {
            extent *= 0.5f;
            const glm::uvec3 child = glm::clamp( glm::uvec3( from_corner / extent ), coord * 2u, coord * 2u + 1u );
            entry = nodes[ ( entry & ~ivf::entry_node ) * 8u + shader::irradiance_child_index( child - coord * 2u ) ];
            coord = child;
        }
        if( entry == ivf::entry_empty || ( entry & ivf::entry_node ) != 0 )
        {
            return std::nullopt;
        }
        const glm::vec3 position = ( local - brick_origin( entry ) ) / spacing( bricks[ entry ].level );
        return hit{ .brick = entry, .position = glm::clamp( position, glm::vec3( 0.0f ), glm::vec3( static_cast<float>( ivf::brick_cells ) ) ) };
    }

    irradiance_volume_layout place_irradiance_volume( const irradiance_volume_shape& shape, std::span<const math::box> statics, u32 max_bricks )
    {
        irradiance_volume_layout layout;
        const normalized_shape normalized = normalize( shape );
        layout.size = normalized.size;
        layout.coarse_spacing = normalized.coarse_spacing;
        layout.levels = normalized.levels;
        const float top_extent = layout.coarse_spacing * static_cast<float>( ivf::brick_cells );
        layout.top_counts = glm::clamp( glm::uvec3( glm::ceil( layout.size / top_extent ) ), glm::uvec3( 1u ), glm::uvec3( ivf::max_top_axis ) );
        layout.top.assign( std::size_t( layout.top_counts.x ) * layout.top_counts.y * layout.top_counts.z, ivf::entry_empty );

        const math::box volume{ -0.5f * layout.size, 0.5f * layout.size };
        const glm::vec3 origin = volume.min;

        // 静的な物をローカルの箱にし、かかるレベル 0 のブリックに分けておく
        std::vector<math::box> boxes;
        std::vector<std::vector<u32>> by_top( layout.top.size() );
        const glm::mat4 to_local = glm::inverse( shape.world );
        const float distance = std::max( shape.surface_distance, 0.0f );
        for( const math::box& s : statics )
        {
            const math::box b = local_box( s, to_local, distance );
            if( !b.overlaps( volume ) )
            {
                continue;
            }
            const u32 index = static_cast<u32>( boxes.size() );
            boxes.push_back( b );
            const glm::uvec3 first = glm::uvec3( glm::clamp( ( b.min - origin ) / top_extent, glm::vec3( 0.0f ), glm::vec3( layout.top_counts - 1u ) ) );
            const glm::uvec3 last = glm::uvec3( glm::clamp( ( b.max - origin ) / top_extent, glm::vec3( 0.0f ), glm::vec3( layout.top_counts - 1u ) ) );
            for( u32 z = first.z; z <= last.z; ++z )
            {
                for( u32 y = first.y; y <= last.y; ++y )
                {
                    for( u32 x = first.x; x <= last.x; ++x )
                    {
                        by_top[ x + layout.top_counts.x * ( y + layout.top_counts.y * z ) ].push_back( index );
                    }
                }
            }
        }

        std::vector<pending_brick> current;
        current.reserve( layout.top.size() );
        for( u32 z = 0; z < layout.top_counts.z; ++z )
        {
            for( u32 y = 0; y < layout.top_counts.y; ++y )
            {
                for( u32 x = 0; x < layout.top_counts.x; ++x )
                {
                    const u32 target = x + layout.top_counts.x * ( y + layout.top_counts.y * z );
                    current.push_back( { .level = 0, .coord = glm::uvec3( x, y, z ), .target = target, .statics = std::move( by_top[ target ] ) } );
                }
            }
        }

        const auto set_entry = [ & ]( u32 target, u32 entry ) {
            ( ( target & ivf::entry_node ) != 0 ? layout.nodes[ target & ~ivf::entry_node ] : layout.top[ target ] ) = entry;
        };
        const auto bounds_of = [ & ]( u32 level, glm::uvec3 coord ) {
            const float extent = top_extent / static_cast<float>( 1u << level );
            const glm::vec3 low = origin + glm::vec3( coord ) * extent;
            return math::box{ low, low + glm::vec3( extent ) };
        };
        const auto make_leaf = [ & ]( const pending_brick& p ) {
            set_entry( p.target, static_cast<u32>( layout.bricks.size() ) );
            layout.bricks.push_back( { .level = p.level, .coord = { p.coord.x, p.coord.y, p.coord.z } } );
        };

        bool stopped = false;
        while( !current.empty() )
        {
            // 分けるブリック: 次のレベルがあり、広げた静的な物の箱にかかるもの
            std::vector<bool> split( current.size(), false );
            std::size_t split_count = 0;
            for( std::size_t i = 0; i < current.size(); ++i )
            {
                const pending_brick& p = current[ i ];
                if( p.level + 1 >= layout.levels )
                {
                    continue;
                }
                const math::box b = bounds_of( p.level, p.coord );
                split[ i ] = std::any_of( p.statics.begin(), p.statics.end(), [ & ]( u32 s ) { return boxes[ s ].overlaps( b ); } );
                if( split[ i ] )
                {
                    ++split_count;
                }
            }
            // 分けると葉が増えすぎる、ノードが足りないなら、このレベルで止める
            const std::size_t leaves = layout.bricks.size() + current.size() - split_count + split_count * 8;
            if( split_count > 0 && ( leaves > max_bricks || layout.nodes.size() / 8 + split_count > ivf::max_nodes ) )
            {
                std::fill( split.begin(), split.end(), false );
                stopped = true;
            }
            std::vector<pending_brick> next;
            for( std::size_t i = 0; i < current.size(); ++i )
            {
                pending_brick& p = current[ i ];
                if( !split[ i ] )
                {
                    make_leaf( p );
                    continue;
                }
                const u32 node = static_cast<u32>( layout.nodes.size() / 8 );
                layout.nodes.resize( layout.nodes.size() + 8, ivf::entry_empty );
                set_entry( p.target, node | ivf::entry_node );
                for( u32 c = 0; c < 8; ++c )
                {
                    const glm::uvec3 offset( c & 1u, ( c >> 1 ) & 1u, ( c >> 2 ) & 1u );
                    const glm::uvec3 coord = p.coord * 2u + offset;
                    const math::box b = bounds_of( p.level + 1, coord );
                    if( !b.overlaps( volume ) )
                    {
                        continue;   // ボリュームの外は値を持たない
                    }
                    pending_brick child{ .level = p.level + 1, .coord = coord, .target = ( node * 8u + c ) | ivf::entry_node, .statics = {} };
                    for( const u32 s : p.statics )
                    {
                        if( boxes[ s ].overlaps( b ) )
                        {
                            child.statics.push_back( s );
                        }
                    }
                    next.push_back( std::move( child ) );
                }
            }
            current = std::move( next );
        }
        if( stopped )
        {
            log_warning( "照度のボリュームのブリックが {} 個を超えるので、細かいレベルを途中で止めました", max_bricks );
        }
        return layout;
    }

    bool irradiance_volume_matches( const irradiance_volume_shape& shape, const irradiance_volume_data& data ) noexcept
    {
        constexpr float tolerance = 1e-3f;
        for( int column = 0; column < 4; ++column )
        {
            if( glm::any( glm::greaterThan( glm::abs( shape.world[ column ] - data.world[ column ] ), glm::vec4( tolerance ) ) ) )
            {
                return false;
            }
        }
        const normalized_shape normalized = normalize( shape );
        return glm::all( glm::lessThanEqual( glm::abs( normalized.size - data.layout.size ), glm::vec3( tolerance ) ) ) &&
               std::abs( normalized.coarse_spacing - data.layout.coarse_spacing ) <= tolerance && normalized.levels == data.layout.levels;
    }

    asset::irradiance_volume_format::probe pack_irradiance_probe( const shader::sh_l1::rgb& sh ) noexcept
    {
        const shader::irradiance_texels t = shader::irradiance_texels_of( sh );
        const float values[ 12 ] = { t.t0.x, t.t0.y, t.t0.z, t.t0.w, t.t1.x, t.t1.y, t.t1.z, t.t1.w, t.t2.x, t.t2.y, t.t2.z, t.t2.w };
        ivf::probe packed = {};
        for( u32 i = 0; i < 12; ++i )
        {
            packed.values[ i ] = glm::packHalf1x16( values[ i ] );
        }
        return packed;
    }

    shader::sh_l1::rgb unpack_irradiance_probe( const asset::irradiance_volume_format::probe& probe ) noexcept
    {
        float v[ 12 ];
        for( u32 i = 0; i < 12; ++i )
        {
            v[ i ] = glm::unpackHalf1x16( probe.values[ i ] );
        }
        return shader::irradiance_sh_of( glm::vec4( v[ 0 ], v[ 1 ], v[ 2 ], v[ 3 ] ), glm::vec4( v[ 4 ], v[ 5 ], v[ 6 ], v[ 7 ] ),
                                         glm::vec4( v[ 8 ], v[ 9 ], v[ 10 ], v[ 11 ] ) );
    }

    std::optional<glm::vec3> irradiance_volume_data::sample( glm::vec3 local, glm::vec3 normal ) const noexcept
    {
        const std::optional<irradiance_volume_layout::hit> found = layout.find( local );
        if( !found || probes.size() < std::size_t( found->brick + 1 ) * ivf::brick_probe_count )
        {
            return std::nullopt;
        }
        const glm::uvec3 base = glm::min( glm::uvec3( found->position ), glm::uvec3( ivf::brick_cells - 1 ) );
        const glm::vec3 f = found->position - glm::vec3( base );
        shader::sh_l1::rgb sh = shader::sh_l1::zero();
        for( u32 corner = 0; corner < 8; ++corner )
        {
            const glm::uvec3 offset( corner & 1u, ( corner >> 1 ) & 1u, ( corner >> 2 ) & 1u );
            const glm::vec3 w = glm::mix( 1.0f - f, f, glm::vec3( offset ) );
            const u32 index = found->brick * ivf::brick_probe_count + shader::irradiance_probe_index( base + offset );
            sh = shader::sh_l1::add_scaled( sh, unpack_irradiance_probe( probes[ index ] ), w.x * w.y * w.z );
        }
        return shader::sh_l1::irradiance( sh, glm::normalize( normal ) );
    }

    u64 irradiance_volume_data::next_serial() noexcept
    {
        static std::atomic<u64> counter{ 0 };
        return counter.fetch_add( 1, std::memory_order_relaxed ) + 1;
    }

    result<irradiance_volume_data> irradiance_volume_data::load( std::vector<std::byte> file, const guid& asset_id )
    {
        auto view = asset::irradiance_volume_file_view::open( file );
        if( !view )
        {
            return view.error();
        }
        if( view->asset_guid() != asset_id )
        {
            return make_error( "ファイル内の GUID がマニフェストと一致しません" );
        }
        const asset::irradiance_volume_file_contents& c = view->contents();
        irradiance_volume_data data;
        data.id = asset_id;
        std::memcpy( glm::value_ptr( data.world ), c.info.world, sizeof( c.info.world ) );
        data.layout.size = glm::vec3( c.info.size[ 0 ], c.info.size[ 1 ], c.info.size[ 2 ] );
        data.layout.coarse_spacing = c.info.coarse_spacing;
        data.layout.levels = c.info.levels;
        data.layout.top_counts = glm::uvec3( c.info.top_counts[ 0 ], c.info.top_counts[ 1 ], c.info.top_counts[ 2 ] );
        data.layout.top.assign( c.top.begin(), c.top.end() );
        data.layout.nodes.assign( c.nodes.begin(), c.nodes.end() );
        data.layout.bricks.assign( c.bricks.begin(), c.bricks.end() );
        data.probes.assign( c.probes.begin(), c.probes.end() );
        return data;
    }

    std::vector<std::byte> write_irradiance_volume( const irradiance_volume_data& data )
    {
        const irradiance_volume_layout& l = data.layout;
        asset::irradiance_volume_file_contents c;
        c.info.size[ 0 ] = l.size.x;
        c.info.size[ 1 ] = l.size.y;
        c.info.size[ 2 ] = l.size.z;
        c.info.levels = l.levels;
        std::memcpy( c.info.world, glm::value_ptr( data.world ), sizeof( c.info.world ) );
        c.info.coarse_spacing = l.coarse_spacing;
        c.info.top_counts[ 0 ] = l.top_counts.x;
        c.info.top_counts[ 1 ] = l.top_counts.y;
        c.info.top_counts[ 2 ] = l.top_counts.z;
        c.info.brick_count = static_cast<u32>( l.bricks.size() );
        c.info.node_count = static_cast<u32>( l.nodes.size() / 8 );
        c.top = l.top;
        c.nodes = l.nodes;
        c.bricks = l.bricks;
        c.probes = data.probes;
        return asset::write_irradiance_volume_file( c, data.id );
    }

    irradiance_probe_set irradiance_probe_set_of( const irradiance_volume_layout& layout, const glm::mat4& world )
    {
        struct cell_hash
        {
            std::size_t operator()( const glm::i64vec3& c ) const noexcept
            {
                return std::hash<i64>()( c.x * 73856093 ) ^ std::hash<i64>()( c.y * 19349663 ) ^ std::hash<i64>()( c.z * 83492791 );
            }
        };
        irradiance_probe_set set;
        set.of_probe.resize( layout.bricks.size() * ivf::brick_probe_count );
        // 同じ位置かは、一番細かい間隔の 1/4 の格子で見分ける
        const float unit = layout.spacing( layout.levels > 0 ? layout.levels - 1 : 0 ) * 0.25f;
        std::unordered_map<glm::i64vec3, u32, cell_hash> seen;
        for( u32 brick = 0; brick < layout.bricks.size(); ++brick )
        {
            for( u32 probe = 0; probe < ivf::brick_probe_count; ++probe )
            {
                const glm::vec3 local = layout.probe_position( brick, probe );
                const glm::i64vec3 cell( glm::round( glm::dvec3( local ) / static_cast<double>( unit ) ) );
                const auto [ found, added ] = seen.try_emplace( cell, static_cast<u32>( set.positions.size() ) );
                if( added )
                {
                    set.positions.push_back( glm::vec3( world * glm::vec4( local, 1.0f ) ) );
                }
                set.of_probe[ std::size_t( brick ) * ivf::brick_probe_count + probe ] = found->second;
            }
        }
        return set;
    }

    irradiance_volume_data finish_irradiance_volume( irradiance_volume_layout layout, const glm::mat4& world, const irradiance_probe_set& set,
                                                     std::span<const shader::sh_l1::rgb> sh, std::span<const float> back_ratio, float inside_ratio )
    {
        const std::size_t count = set.positions.size();
        std::vector<shader::sh_l1::rgb> values( count, shader::sh_l1::zero() );
        std::vector<bool> usable( count, false );
        for( std::size_t i = 0; i < count && i < sh.size() && i < back_ratio.size(); ++i )
        {
            values[ i ] = sh[ i ];
            usable[ i ] = back_ratio[ i ] <= inside_ratio;
        }

        // 物の中のプローブを、ブリックの中の隣(6 方向)の使えるプローブの平均で埋める。埋めたものは次の回から隣として使う
        const u32 n = ivf::brick_probes;
        constexpr u32 max_passes = 2 * ivf::brick_probes;
        for( u32 pass = 0; pass < max_passes; ++pass )
        {
            std::vector<std::pair<u32, shader::sh_l1::rgb>> filled;
            for( std::size_t brick = 0; brick < layout.bricks.size(); ++brick )
            {
                const u32* ids = set.of_probe.data() + brick * ivf::brick_probe_count;
                for( u32 z = 0; z < n; ++z )
                {
                    for( u32 y = 0; y < n; ++y )
                    {
                        for( u32 x = 0; x < n; ++x )
                        {
                            const u32 id = ids[ shader::irradiance_probe_index( glm::uvec3( x, y, z ) ) ];
                            if( usable[ id ] )
                            {
                                continue;
                            }
                            shader::sh_l1::rgb sum = shader::sh_l1::zero();
                            u32 neighbors = 0;
                            const glm::ivec3 here( x, y, z );
                            for( const glm::ivec3 step : { glm::ivec3( 1, 0, 0 ), glm::ivec3( -1, 0, 0 ), glm::ivec3( 0, 1, 0 ), glm::ivec3( 0, -1, 0 ),
                                                           glm::ivec3( 0, 0, 1 ), glm::ivec3( 0, 0, -1 ) } )
                            {
                                const glm::ivec3 q = here + step;
                                if( glm::any( glm::lessThan( q, glm::ivec3( 0 ) ) ) || glm::any( glm::greaterThanEqual( q, glm::ivec3( n ) ) ) )
                                {
                                    continue;
                                }
                                const u32 other = ids[ shader::irradiance_probe_index( glm::uvec3( q ) ) ];
                                if( usable[ other ] )
                                {
                                    sum = shader::sh_l1::add_scaled( sum, values[ other ], 1.0f );
                                    ++neighbors;
                                }
                            }
                            if( neighbors > 0 )
                            {
                                filled.emplace_back( id, shader::sh_l1::add_scaled( shader::sh_l1::zero(), sum, 1.0f / static_cast<float>( neighbors ) ) );
                            }
                        }
                    }
                }
            }
            if( filled.empty() )
            {
                break;
            }
            for( const auto& [ id, value ] : filled )
            {
                values[ id ] = value;
                usable[ id ] = true;
            }
        }

        // 残ったもの(ブリックごと物の中)は、使えるプローブ全体の平均
        shader::sh_l1::rgb average = shader::sh_l1::zero();
        u32 usable_count = 0;
        for( std::size_t i = 0; i < count; ++i )
        {
            if( usable[ i ] )
            {
                average = shader::sh_l1::add_scaled( average, values[ i ], 1.0f );
                ++usable_count;
            }
        }
        if( usable_count > 0 )
        {
            average = shader::sh_l1::add_scaled( shader::sh_l1::zero(), average, 1.0f / static_cast<float>( usable_count ) );
        }

        irradiance_volume_data data;
        data.world = world;
        data.probes.resize( set.of_probe.size() );
        for( std::size_t i = 0; i < set.of_probe.size(); ++i )
        {
            const u32 id = set.of_probe[ i ];
            data.probes[ i ] = pack_irradiance_probe( usable[ id ] ? values[ id ] : average );
        }
        data.layout = std::move( layout );
        return data;
    }

    irradiance_atlas_layout irradiance_atlas_layout_of( u32 bricks ) noexcept
    {
        irradiance_atlas_layout atlas;
        atlas.row_bricks = std::clamp( bricks, 1u, shader::irradiance_atlas_max_row_bricks );
        const u32 rows = std::max( ( bricks + atlas.row_bricks - 1 ) / atlas.row_bricks, 1u );
        atlas.width = atlas.row_bricks * shader::irradiance_atlas_brick_width;
        atlas.height = rows * shader::irradiance_atlas_brick_height;
        return atlas;
    }

    std::array<std::vector<u16>, 3> irradiance_atlas_texels( const irradiance_volume_data& data, const irradiance_atlas_layout& atlas )
    {
        std::array<std::vector<u16>, 3> texels;
        for( std::vector<u16>& t : texels )
        {
            t.assign( std::size_t( atlas.width ) * atlas.height * 4, 0 );
        }
        const std::size_t bricks = std::min( data.layout.bricks.size(), data.probes.size() / ivf::brick_probe_count );
        for( std::size_t brick = 0; brick < bricks; ++brick )
        {
            const glm::uvec2 origin = shader::irradiance_atlas_origin( static_cast<u32>( brick ), atlas.row_bricks );
            for( u32 z = 0; z < ivf::brick_probes; ++z )
            {
                for( u32 y = 0; y < ivf::brick_probes; ++y )
                {
                    for( u32 x = 0; x < ivf::brick_probes; ++x )
                    {
                        const ivf::probe& p = data.probes[ brick * ivf::brick_probe_count + shader::irradiance_probe_index( glm::uvec3( x, y, z ) ) ];
                        const std::size_t texel = ( std::size_t( origin.y + y ) * atlas.width + origin.x + z * ivf::brick_probes + x ) * 4;
                        for( u32 plane = 0; plane < 3; ++plane )
                        {
                            std::copy_n( p.values + plane * 4, 4, texels[ plane ].begin() + static_cast<std::ptrdiff_t>( texel ) );
                        }
                    }
                }
            }
        }
        return texels;
    }

    std::vector<u32> irradiance_tree_of( const irradiance_volume_layout& layout )
    {
        std::vector<u32> tree( layout.top );
        tree.insert( tree.end(), layout.nodes.begin(), layout.nodes.end() );
        return tree;
    }

    std::vector<u32> irradiance_bricks_of( const irradiance_volume_layout& layout )
    {
        std::vector<u32> out;
        out.reserve( layout.bricks.size() * 4 );
        for( const ivf::brick_info& b : layout.bricks )
        {
            out.insert( out.end(), { b.coord[ 0 ], b.coord[ 1 ], b.coord[ 2 ], b.level } );
        }
        return out;
    }
}
