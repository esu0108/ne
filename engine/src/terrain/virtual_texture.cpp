#include "virtual_texture.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ne::terrain::detail
{
    using namespace ne::render;
    namespace vt = shader::terrain_vt;

    namespace
    {
        constexpr u32 needs_lists = 64;   // terrain_virtual_texture.hlsl と同じ
        constexpr u32 list_start = 16;
        constexpr std::array<rhi::format, virtual_texture::atlas_count> atlas_formats = {
            rhi::format::r8g8b8a8_unorm, rhi::format::r8g8b8a8_unorm, rhi::format::r10g10b10a2_unorm, rhi::format::r8g8b8a8_unorm,
            rhi::format::r8g8b8a8_unorm };
        constexpr std::array<std::string_view, virtual_texture::atlas_count> atlas_names = { "terrain_vt.color", "terrain_vt.tint", "terrain_vt.normal",
                                                                                             "terrain_vt.surface", "terrain_vt.vary" };

        u32 groups( u32 threads ) noexcept { return rhi::group_count( std::max( threads, 1u ), vt::list_group ); }

        template <typename T>
        void hash_bytes( u64& h, const T& value ) noexcept
        {
            const auto* bytes = reinterpret_cast<const unsigned char*>( &value );
            for( std::size_t i = 0; i < sizeof( T ); ++i )
            {
                h = ( h ^ bytes[ i ] ) * 1099511628211ull;   // FNV-1a
            }
        }
    }

    vt_windows vt_windows_at( glm::vec2 camera, float texel, u32 levels ) noexcept
    {
        vt_windows windows{};
        for( u32 level = 0; level < std::min( levels, vt::max_levels ); ++level )
        {
            const shader::uint2 w = vt::window_of( camera, texel, level );
            shader::uint4& out = windows[ level / 2 ];
            if( level % 2 == 0 )
            {
                out.x = w.x;
                out.y = w.y;
            }
            else
            {
                out.z = w.x;
                out.w = w.y;
            }
        }
        return windows;
    }

    u32 vt_pin_level( glm::vec2 size, float texel, u32 levels ) noexcept
    {
        const float extent = std::max( size.x, size.y );
        for( u32 level = 0; level < levels; ++level )
        {
            if( vt::page_size( texel, level ) * 2.0f >= extent )
            {
                return level;
            }
        }
        return levels > 0 ? levels - 1 : 0;
    }

    u32 vt_slots_for( u32 width, u32 height ) noexcept
    {
        constexpr double texels_per_pixel = 3.5;
        const double slots = double( width ) * double( height ) * texels_per_pixel / double( vt::page_texels * vt::page_texels );
        return std::clamp( static_cast<u32>( std::ceil( std::sqrt( slots ) ) ), 8u, 63u );
    }

    void vt_dirty_tiles::reset( glm::vec2 low, glm::vec2 high, float tile_size )
    {
        tile = std::max( tile_size, 1e-3f );
        origin = low;
        tiles_x = std::max( static_cast<u32>( std::ceil( ( high.x - low.x ) / tile ) ), 1u );
        tiles_z = std::max( static_cast<u32>( std::ceil( ( high.y - low.y ) / tile ) ), 1u );
        tiles.assign( std::size_t( ( tiles_x + 3u ) & ~3u ) * tiles_z, 0 );
        bounds = { tiles_x, tiles_z, 0u, 0u };
    }

    void vt_dirty_tiles::mark( const world_rect& rect, float margin, u8 flag )
    {
        if( tiles.empty() )
        {
            return;
        }
        const glm::vec2 low = glm::floor( ( rect.min - margin - origin ) / tile );
        const glm::vec2 high = glm::floor( ( rect.max + margin - origin ) / tile ) + 1.0f;
        const u32 x0 = static_cast<u32>( std::clamp( low.x, 0.0f, float( tiles_x ) ) );
        const u32 z0 = static_cast<u32>( std::clamp( low.y, 0.0f, float( tiles_z ) ) );
        const u32 x1 = static_cast<u32>( std::clamp( high.x, 0.0f, float( tiles_x ) ) );
        const u32 z1 = static_cast<u32>( std::clamp( high.y, 0.0f, float( tiles_z ) ) );
        if( x0 >= x1 || z0 >= z1 )
        {
            return;
        }
        const u32 pitch = ( tiles_x + 3u ) & ~3u;
        for( u32 z = z0; z < z1; ++z )
        {
            for( u32 x = x0; x < x1; ++x )
            {
                tiles[ std::size_t( z ) * pitch + x ] |= flag;
            }
        }
        bounds = { std::min( bounds.x, x0 ), std::min( bounds.y, z0 ), std::max( bounds.z, x1 ), std::max( bounds.w, z1 ) };
    }

    u64 vt_settings_hash( const shader::terrain_frame& frame ) noexcept
    {
        // 見る向き・距離・時間で変わる部分(view_projection・LOD・グリッドの線・草の時刻・遠くの森の色)と、パスの中で入れる番号は数えない
        shader::terrain_frame f = frame;
        f.view_projection = {};
        f.lod_position = {};
        std::ranges::fill( f.morph, shader::float4{} );
        f.overlay = {};
        f.grass.time = 0.0f;
        std::ranges::fill( f.cover_far, shader::terrain_cover_far{} );
        f.vt = {};
        f.debug &= ~( shader::terrain_debug_show_lod | shader::terrain_debug_show_vt );   // 色を変えるだけ(ためる値は同じ)
        u64 h = 14695981039346656037ull;
        hash_bytes( h, f );
        return h;
    }

    result<virtual_texture> virtual_texture::create( const feature_context& context )
    {
        pipelines p;
        for( auto [ name, out ] : { std::pair{ "ne.terrain_vt_clear.cs", &p.clear }, std::pair{ "ne.terrain_vt_begin.cs", &p.begin },
                                    std::pair{ "ne.terrain_vt_parents.cs", &p.parents }, std::pair{ "ne.terrain_vt_mark.cs", &p.mark },
                                    std::pair{ "ne.terrain_vt_invalidate.cs", &p.invalidate }, std::pair{ "ne.terrain_vt_victims.cs", &p.victims },
                                    std::pair{ "ne.terrain_vt_assign.cs", &p.assign } } )
        {
            auto created = context.create_compute_pipeline( name );
            if( !created )
            {
                return created.error();
            }
            *out = std::move( created ).value();
        }
        return virtual_texture( std::move( p ) );
    }

    rhi::format virtual_texture::atlas_format( u32 index ) noexcept
    {
        return atlas_formats[ index ];
    }

    virtual_texture::resources virtual_texture::begin( render_graph& graph, const virtual_texture_settings& settings, glm::vec2 camera,
                                                       glm::vec2 terrain_min, glm::vec2 terrain_max, u64 hash, bool rebuild )
    {
        resources r;
        r.settings = settings;
        r.settings.levels = std::clamp( settings.levels, 1u, vt::max_levels );
        r.settings.slots_x = std::clamp( settings.slots_x, 1u, 63u );   // 枠は max_slots まで
        const u32 levels = r.settings.levels;
        const u32 slot_count = r.settings.slots_x * r.settings.slots_x;
        const rg_persistent_buffer table = graph.persistent_buffer( "terrain_vt.table", { u64( levels ) * vt::table_entries * 4u } );
        const rg_persistent_buffer slots = graph.persistent_buffer( "terrain_vt.slots", { u64( slot_count ) * sizeof( vt::slot_state ) } );   // 大きさが変わると作り直す
        const rg_persistent_buffer requests = graph.persistent_buffer( "terrain_vt.requests", { u64( vt::request_words ) * 4u } );
        const u32 size = atlas_size( r.settings );
        bool kept = table.valid && slots.valid && requests.valid && hash == m_hash && !rebuild;
        std::array<rg_persistent_texture, atlas_count> atlas;
        for( u32 i = 0; i < atlas_count; ++i )
        {
            atlas[ i ] = graph.persistent_texture( atlas_names[ i ], { .width = size, .height = size, .format = atlas_formats[ i ] } );
            kept = kept && atlas[ i ].valid;
        }
        kept = kept && m_content.holds( atlas[ 0 ] );
        m_content.wrote( atlas[ 0 ] );   // ページを作るパス(terrain_vt.bake)が毎フレーム書く
        m_hash = hash;
        r.table = table.buffer;
        r.slots = slots.buffer;
        r.requests = requests.buffer;
        for( u32 i = 0; i < atlas_count; ++i )
        {
            r.atlas[ i ] = atlas[ i ].texture;
        }
        r.frame = ++m_frame;
        r.windows = vt_windows_at( camera, r.settings.texel, levels );
        r.pin_level = vt_pin_level( terrain_max - terrain_min, r.settings.texel, levels );
        r.terrain_min = terrain_min;
        r.terrain_max = terrain_max;
        if( kept )
        {
            return r;
        }
        // 作り直した・決まりが変わった: 表・枠・要求を全部 0 にする(アトラスの中身は表から引かれなくなる)
        struct clear_data
        {
            rg_buffer table;
            rg_buffer slots;
            rg_buffer requests;
        };
        const clear_data& cleared = graph.add_pass<clear_data>(
            "terrain_vt.clear", queue_type::graphics,
            [ & ]( rg_builder& builder, clear_data& d ) {
                d.table = builder.write( r.table );
                d.slots = builder.write( r.slots );
                d.requests = builder.write( r.requests );
            },
            [ pipeline = m_pipelines.clear.get(), constants = update_constants( r, nullptr ), slot_count ]( const clear_data& d, rg_context& context ) {
                rhi::command_context& commands = context.commands();
                commands.set_pipeline( pipeline );
                commands.set_constant_buffer( constants );
                const std::array uavs = { context.uav( d.table ), context.uav( d.slots ), context.uav( d.requests ) };
                commands.set_unordered_access( uavs );
                commands.dispatch( groups( std::max( { constants.levels * vt::table_entries, slot_count, vt::request_words } ) ) );
            } );
        r.table = cleared.table;
        r.slots = cleared.slots;
        r.requests = cleared.requests;
        return r;
    }

    shader::terrain_vt::frame virtual_texture::frame( const resources& r, rg_context& context, rg_buffer table, std::span<const rg_texture> atlas,
                                                      rg_buffer jobs, u32 far_covers )
    {
        vt::frame f{};
        f.table = table ? context.bindless( table ) : shader::invalid_index;
        std::array<u32, atlas_count> indices;
        indices.fill( shader::invalid_index );
        for( std::size_t i = 0; i < std::min<std::size_t>( atlas.size(), atlas_count ); ++i )
        {
            indices[ i ] = atlas[ i ] ? context.bindless( atlas[ i ] ) : shader::invalid_index;
        }
        f.color = indices[ 0 ];
        f.tint = indices[ 1 ];
        f.normal = indices[ 2 ];
        f.surface = indices[ 3 ];
        f.vary = indices[ 4 ];
        f.levels = r.settings.levels;
        f.slots_x = r.settings.slots_x;
        f.texel = r.settings.texel;
        f.atlas_inverse = 1.0f / static_cast<float>( atlas_size( r.settings ) );
        f.far_covers = far_covers;
        f.jobs = jobs ? context.bindless( jobs ) : shader::invalid_index;
        f.padding = {};
        std::ranges::copy( r.windows, std::begin( f.windows ) );
        return f;
    }

    shader::terrain_vt::update virtual_texture::update_constants( const resources& r, const vt_dirty_tiles* dirty ) noexcept
    {
        vt::update u{};
        u.levels = r.settings.levels;
        u.slot_count = r.settings.slots_x * r.settings.slots_x;
        u.frame = r.frame;
        u.keep = r.settings.keep;
        u.budget = r.settings.budget;
        u.pin_level = r.pin_level;
        u.texel = r.settings.texel;
        u.refresh = r.settings.refresh;
        u.terrain_min = r.terrain_min;
        u.terrain_max = r.terrain_max;
        u.dirty = shader::invalid_index;   // パスの中で入れる
        if( dirty != nullptr )
        {
            u.dirty_tiles_x = dirty->tiles_x;
            u.dirty_tiles_z = dirty->tiles_z;
            u.dirty_tile = dirty->tile;
            u.dirty_origin = dirty->origin;
            u.dirty_bounds = dirty->bounds;
        }
        std::ranges::copy( r.windows, std::begin( u.windows ) );
        return u;
    }

    rg_buffer virtual_texture::add_update( render_graph& graph, const resources& r, const vt_dirty_tiles& dirty ) const
    {
        const u32 levels = r.settings.levels;
        const u32 slot_count = r.settings.slots_x * r.settings.slots_x;
        const u32 budget = std::max( r.settings.budget, 1u );
        const vt::update constants = update_constants( r, &dirty );
        struct update_data
        {
            rg_buffer table;
            rg_buffer slots;
            rg_buffer requests;
            rg_buffer needs;
            rg_buffer lists;
            rg_buffer jobs;
            rg_buffer dirty;   // 書き換えた所の表(invalidate だけ。読む)
        };
        // 6 つの UAV を u0〜u5 に置いて dispatch する
        const auto run = [ constants ]( rhi::pipeline_handle pipeline, u32 threads ) {
            return [ pipeline, constants, threads ]( const update_data& d, rg_context& context ) {
                vt::update bound = constants;
                bound.dirty = d.dirty ? context.bindless( d.dirty ) : shader::invalid_index;
                rhi::command_context& commands = context.commands();
                commands.set_pipeline( pipeline );
                commands.set_constant_buffer( bound );
                const std::array uavs = { context.uav( d.table ), context.uav( d.slots ), context.uav( d.requests ),
                                          context.uav( d.needs ), context.uav( d.lists ), context.uav( d.jobs ) };
                commands.set_unordered_access( uavs );
                commands.dispatch( groups( threads ) );
            };
        };
        const auto use = []( rg_builder& builder, const update_data& in, update_data& d ) {
            d.table = builder.write( in.table );
            d.slots = builder.write( in.slots );
            d.requests = builder.write( in.requests );
            d.needs = builder.write( in.needs );
            d.lists = builder.write( in.lists );
            d.jobs = builder.write( in.jobs );
        };
        const update_data& begun = graph.add_pass<update_data>(
            "terrain_vt.begin", queue_type::graphics,
            [ & ]( rg_builder& builder, update_data& d ) {
                const update_data in{ .table = r.table,
                                      .slots = r.slots,
                                      .requests = r.requests,
                                      .needs = builder.create_buffer( "terrain_vt.needs", { needs_lists + u64( levels ) * vt::table_entries * 4u } ),
                                      .lists = builder.create_buffer( "terrain_vt.lists", { list_start + u64( slot_count ) * 3u * 4u } ),
                                      .jobs = builder.create_buffer( "terrain_vt.jobs", { list_start + u64( budget ) * sizeof( vt::job ) } ) };
                use( builder, in, d );
            },
            run( m_pipelines.begin.get(), 16u ) );
        const update_data& widened = graph.add_pass<update_data>(
            "terrain_vt.parents", queue_type::graphics, [ & ]( rg_builder& builder, update_data& d ) { use( builder, begun, d ); },
            run( m_pipelines.parents.get(), vt::request_words ) );
        const update_data* last = &graph.add_pass<update_data>(
            "terrain_vt.mark", queue_type::graphics, [ & ]( rg_builder& builder, update_data& d ) { use( builder, widened, d ); },
            run( m_pipelines.mark.get(), levels * vt::table_entries ) );
        if( !dirty.empty() )
        {
            // 書き換えた所の表を送り、かかるページに作り直しのフラグを付ける
            struct upload_data
            {
                rg_buffer dirty;
            };
            const rg_buffer uploaded =
                graph
                    .add_pass<upload_data>(
                        "terrain_vt.dirty.upload", queue_type::graphics,
                        [ & ]( rg_builder& builder, upload_data& d ) {
                            d.dirty = builder.write( builder.create_buffer( "terrain_vt.dirty", { std::max<u64>( dirty.tiles.size(), 4u ) } ), rg_access::copy_dest );
                        },
                        [ tiles = dirty.tiles ]( const upload_data& d, rg_context& context ) {
                            context.commands().update_buffer( context.buffer( d.dirty ), 0, std::as_bytes( std::span( tiles ) ) );
                        } )
                    .dirty;
            const update_data& previous = *last;
            last = &graph.add_pass<update_data>(
                "terrain_vt.invalidate", queue_type::graphics,
                [ & ]( rg_builder& builder, update_data& d ) {
                    use( builder, previous, d );
                    d.dirty = builder.read( uploaded );
                },
                run( m_pipelines.invalidate.get(), slot_count ) );
        }
        const update_data& marked = *last;
        const update_data& listed = graph.add_pass<update_data>(
            "terrain_vt.victims", queue_type::graphics, [ & ]( rg_builder& builder, update_data& d ) { use( builder, marked, d ); },
            run( m_pipelines.victims.get(), std::max( slot_count, vt::request_words ) ) );
        const update_data& assigned = graph.add_pass<update_data>(
            "terrain_vt.assign", queue_type::graphics, [ & ]( rg_builder& builder, update_data& d ) { use( builder, listed, d ); },
            run( m_pipelines.assign.get(), budget ) );
        return assigned.jobs;
    }
}
