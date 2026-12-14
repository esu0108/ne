#include "ne/render/light_probes.h"

#include "render/light_probes/common.h"

#include "ne/asset/light_probe_file.h"
#include "ne/core/hash.h"
#include "ne/core/math.h"

#include <glm/gtc/type_ptr.hpp>

#include <cstring>

// 公開の関数とファイルの型。planner は engine/src/render/light_probes/ の部品(planner.cpp が順に呼ぶ)

namespace ne::render
{
    using namespace light_probe_detail;

    static_assert( lpf::probe_bytes == shader::light_probe_stride, ".nprobes のプローブの大きさが GPU の並びと合いません" );
    static_assert( lpf::brick_size == shader::light_probe_brick_size && lpf::brick_probes == shader::light_probe_brick_probes,
                   ".nprobes のブリックの大きさが GPU の並びと合いません" );
    static_assert( sizeof( lpf::brick_entry::ambient ) == sizeof( shader::light_probe_ambient ), "粗い代わりの並びが GPU と合いません" );

    namespace
    {
        // 間隔 spacing のときに、カメラの周り(半径 reach)に入りうるブリックの数と、ボリュームのすべてのブリックの数
        std::pair<u64, u64> brick_demand( const glm::mat4& world, glm::vec3 box, float spacing, float reach ) noexcept
        {
            u64 nearby = 1;
            u64 total = 1;
            for( int axis = 0; axis < 3; ++axis )
            {
                const float length = axis_length( world, box, axis );
                const u32 count = axis_count( length, spacing );
                const u32 bricks = lpf::bricks_along( count );
                const double brick_length = static_cast<double>( length ) / count * brick_size;
                const double span = brick_length > 0.0 ? 2.0 * static_cast<double>( reach ) / brick_length + 1.0 : static_cast<double>( bricks );
                nearby *= span < static_cast<double>( bricks ) ? static_cast<u64>( std::ceil( span ) ) : bricks;
                total *= bricks;
            }
            return { nearby, total };
        }

        float probe_state( const std::byte* probe ) noexcept
        {
            float state = 0.0f;
            std::memcpy( &state, probe + 12, 4 );
            return state;
        }

        // プローブの照度のマップを向き direction で双一次補間する(シェーダーの ne_probe_irradiance_at() と同じ)
        glm::vec3 irradiance_at( const std::byte* probe, glm::vec3 direction ) noexcept
        {
            constexpr u32 size = shader::light_probe_irradiance_size;
            const glm::vec2 c = ( shader::oct_encode( direction ) * 0.5f + 0.5f ) * static_cast<float>( size ) - 0.5f;
            const glm::vec2 b = glm::floor( c );
            const glm::vec2 f = c - b;
            glm::vec3 sum( 0.0f );
            for( u32 i = 0; i < 4; ++i )
            {
                const glm::ivec2 o( static_cast<int>( i & 1u ), static_cast<int>( i >> 1 ) );
                const glm::uvec2 t = shader::light_probe_fold_texel( static_cast<int>( b.x ) + o.x, static_cast<int>( b.y ) + o.y, static_cast<int>( size ) );
                std::array<u16, 4> h;
                std::memcpy( h.data(), probe + shader::light_probe_irradiance_offset + ( t.y * size + t.x ) * 8, 8 );
                const float w = ( o.x != 0 ? f.x : 1.0f - f.x ) * ( o.y != 0 ? f.y : 1.0f - f.y );
                sum += glm::vec3( glm::unpackHalf1x16( h[ 0 ] ), glm::unpackHalf1x16( h[ 1 ] ), glm::unpackHalf1x16( h[ 2 ] ) ) * w;
            }
            return sum;
        }

        constexpr std::array<glm::vec3, 6> ambient_axes = { glm::vec3( 1, 0, 0 ), glm::vec3( -1, 0, 0 ), glm::vec3( 0, 1, 0 ),
                                                            glm::vec3( 0, -1, 0 ), glm::vec3( 0, 0, 1 ), glm::vec3( 0, 0, -1 ) };
    }

    glm::mat4 light_probe_data::world() const noexcept
    {
        return glm::make_mat4( info.world );
    }

    const lpf::brick_entry* light_probe_data::find( u32 brick ) const noexcept
    {
        const auto it = std::ranges::lower_bound( bricks, brick, {}, &lpf::brick_entry::index );
        return it != bricks.end() && it->index == brick ? &*it : nullptr;
    }

    result<light_probe_data> light_probe_data::load( std::vector<std::byte> file, const guid& asset_id )
    {
        auto view = asset::light_probe_file_view::open( file );
        if( !view )
        {
            return view.error();
        }
        if( view->asset_guid() != asset_id )
        {
            return make_error( "ファイル内の GUID がマニフェストと一致しません" );
        }
        if( view->is_inline() )
        {
            return make_error( "ライトプローブのインデックスが変換されていません(ブリックの中身を持つ元ファイルです)" );
        }
        light_probe_data data;
        data.id = asset_id;
        data.info = view->info();
        data.bricks.assign( view->bricks().begin(), view->bricks().end() );
        return data;
    }

    result<light_probe_brick> light_probe_brick::load( std::vector<std::byte> file, const guid& asset_id )
    {
        auto view = asset::light_probe_brick_view::open( file );
        if( !view )
        {
            return view.error();
        }
        if( view->asset_guid() != asset_id )
        {
            return make_error( "ファイル内の GUID がマニフェストと一致しません" );
        }
        light_probe_brick brick;
        brick.id = asset_id;
        brick.index = view->info().index;
        brick.probes.assign( view->probes().begin(), view->probes().end() );
        brick.statics.assign( view->statics().begin(), view->statics().end() );
        brick.lighting = view->lighting();
        return brick;
    }

    bool light_probe_lighting::matches( const light_probe_lighting& other ) const noexcept
    {
        const auto close = []( glm::vec3 a, glm::vec3 b ) {
            const float scale = std::max( { glm::length( a ), glm::length( b ), 1e-3f } );
            return glm::length( a - b ) <= relative_tolerance * scale;
        };
        const glm::vec3 a = glm::normalize( sun_direction );
        const glm::vec3 b = glm::normalize( other.sun_direction );
        return glm::dot( a, b ) >= direction_cos && close( sun_illuminance, other.sun_illuminance ) && close( sky_ambient, other.sky_ambient ) &&
               close( ground_ambient, other.ground_ambient ) && environment == other.environment &&
               std::abs( environment_intensity - other.environment_intensity ) <= relative_tolerance * std::max( std::abs( environment_intensity ), 1e-3f ) &&
               std::abs( environment_rotation - other.environment_rotation ) <= rotation_tolerance;
    }

    lpf::lighting_info light_probe_lighting::to_info() const noexcept
    {
        lpf::lighting_info info = {};
        for( int i = 0; i < 3; ++i )
        {
            info.sun_direction[ i ] = sun_direction[ i ];
            info.sun_illuminance[ i ] = sun_illuminance[ i ];
            info.sky_ambient[ i ] = sky_ambient[ i ];
            info.ground_ambient[ i ] = ground_ambient[ i ];
        }
        info.environment = environment;
        info.environment_intensity = environment_intensity;
        info.environment_rotation = environment_rotation;
        return info;
    }

    light_probe_lighting light_probe_lighting::from( const lpf::lighting_info& info ) noexcept
    {
        return { .sun_direction = glm::make_vec3( info.sun_direction ),
                 .sun_illuminance = glm::make_vec3( info.sun_illuminance ),
                 .sky_ambient = glm::make_vec3( info.sky_ambient ),
                 .ground_ambient = glm::make_vec3( info.ground_ambient ),
                 .environment = info.environment,
                 .environment_intensity = info.environment_intensity,
                 .environment_rotation = info.environment_rotation };
    }

    glm::vec3 light_probe_box_size( glm::vec3 size ) noexcept
    {
        glm::vec3 out;
        for( int axis = 0; axis < 3; ++axis )
        {
            out[ axis ] = std::isfinite( size[ axis ] ) ? std::max( std::abs( size[ axis ] ), 0.01f ) : 0.01f;
        }
        return out;
    }

    bool light_probe_usable_world( const glm::mat4& world ) noexcept
    {
        for( int c = 0; c < 4; ++c )
        {
            if( glm::any( glm::isnan( world[ c ] ) ) || glm::any( glm::isinf( world[ c ] ) ) )
            {
                return false;
            }
        }
        return std::abs( glm::determinant( glm::mat3( world ) ) ) > 1e-9f;
    }

    float light_probe_spacing( std::span<const light_probe_volume> volumes, const light_probe_settings& settings ) noexcept
    {
        const float min_spacing = std::isfinite( settings.min_spacing ) ? std::max( settings.min_spacing, 0.01f ) : 0.5f;
        const float reach = std::isfinite( settings.stream_distance ) ? std::max( settings.stream_distance, 0.0f ) : 1e6f;
        const u64 slot_count = settings.slot_count();
        const std::span<const light_probe_volume> used = volumes.first( std::min<std::size_t>( volumes.size(), max_light_probe_volumes ) );
        const auto fits = [ & ]( float spacing ) {
            u64 nearby = 0;
            for( const light_probe_volume& v : used )
            {
                if( !light_probe_usable_world( v.world ) )
                {
                    continue;
                }
                const auto [ n, total ] = brick_demand( v.world, light_probe_box_size( v.size ), spacing, reach );
                if( total > lpf::max_bricks )
                {
                    return false;
                }
                nearby += n;
            }
            return nearby <= slot_count;
        };
        if( fits( min_spacing ) )
        {
            return min_spacing;
        }
        float lo = min_spacing;
        float hi = min_spacing * 2.0f;
        for( int i = 0; i < 64 && !fits( hi ); ++i )
        {
            lo = hi;
            hi *= 2.0f;
        }
        for( int i = 0; i < 40; ++i )   // fits( hi ) で、fits( lo ) でない間を狭める(間隔の比で 1e-5 ほどまで)
        {
            const float mid = std::sqrt( lo * hi );
            if( !( mid > lo && mid < hi ) )
            {
                break;
            }
            ( fits( mid ) ? hi : lo ) = mid;
        }
        return hi;
    }

    glm::uvec3 light_probe_counts( const glm::mat4& world, glm::vec3 size, float spacing ) noexcept
    {
        const glm::vec3 box = light_probe_box_size( size );
        const float step = std::isfinite( spacing ) ? std::max( spacing, 0.01f ) : 1.0f;
        return { axis_count( axis_length( world, box, 0 ), step ), axis_count( axis_length( world, box, 1 ), step ),
                 axis_count( axis_length( world, box, 2 ), step ) };
    }

    glm::vec3 light_probe_position( const glm::mat4& world, glm::vec3 size, glm::uvec3 counts, glm::uvec3 cell ) noexcept
    {
        const glm::vec3 local = ( ( glm::vec3( cell ) + 0.5f ) / glm::vec3( counts ) - 0.5f ) * size;
        return glm::vec3( world * glm::vec4( local, 1.0f ) );
    }

    light_probe_shadow_view light_probe_shadow_projection( const light_probe_bounds& bounds, glm::vec3 sun_direction, float margin, u32 resolution ) noexcept
    {
        const glm::vec3 direction = glm::normalize( sun_direction );
        const glm::vec3 up = std::abs( direction.y ) > 0.99f ? glm::vec3( 0.0f, 0.0f, 1.0f ) : glm::vec3( 0.0f, 1.0f, 0.0f );
        const glm::mat4 light_view = glm::lookAt( glm::vec3( 0.0f ), direction, up );   // 光源の視点(視線は -z)
        const light_probe_bounds box = world_bounds( light_view, bounds.min, bounds.max );
        const glm::vec3 lo = box.min - glm::vec3( margin );
        const glm::vec3 hi = box.max + glm::vec3( margin );
        // 正方形のテクセルにする(xy の広い方にそろえる)
        const glm::vec2 center = ( glm::vec2( lo ) + glm::vec2( hi ) ) * 0.5f;
        const float half = std::max( { ( hi.x - lo.x ) * 0.5f, ( hi.y - lo.y ) * 0.5f, 1e-3f } );
        // reversed-Z の正射影: 光源の側(z = hi.z)が深度 1、奥(z = lo.z)が 0。光源の手前の遮蔽物はパンケーキで 1 に押し込む
        const float near_z = hi.z;
        const float far_z = std::min( lo.z, near_z - 1e-3f );
        glm::mat4 projection( 0.0f );
        projection[ 0 ][ 0 ] = 1.0f / half;
        projection[ 1 ][ 1 ] = 1.0f / half;
        projection[ 3 ][ 0 ] = -center.x / half;
        projection[ 3 ][ 1 ] = -center.y / half;
        projection[ 2 ][ 2 ] = 1.0f / ( near_z - far_z );
        projection[ 3 ][ 2 ] = -far_z / ( near_z - far_z );
        projection[ 3 ][ 3 ] = 1.0f;
        return { .view_projection = projection * light_view, .texel_size = 2.0f * half / static_cast<float>( std::max( resolution, 1u ) ) };
    }

    lpf::static_signature static_signature_of( glm::vec3 center, float radius, u64 hash ) noexcept
    {
        const auto mm = []( float value ) { return static_cast<i32>( std::lround( std::clamp( value, -2.0e6f, 2.0e6f ) * 1000.0f ) ); };
        return { { mm( center.x ), mm( center.y ), mm( center.z ) }, mm( radius ), hash };
    }

    u64 light_probe_static_hash( const math::affine_rows& world, u64 mesh_hash, bool cast_shadows ) noexcept
    {
        fnv1a64 h;
        for( int r = 0; r < 3; ++r )
        {
            for( int c = 0; c < 4; ++c )
            {
                const float scale = c == 3 ? 1000.0f : 10000.0f;   // 移動は 1 mm、回転と拡大は 1e-4
                const float v = std::isfinite( world.rows[ r ][ c ] ) ? std::clamp( world.rows[ r ][ c ], -2.0e6f, 2.0e6f ) : 0.0f;
                h.update( static_cast<u64>( std::llround( static_cast<double>( v ) * scale ) ) );
            }
        }
        h.update( mesh_hash );
        h.update( cast_shadows ? 1ull : 0ull );
        return h.value();
    }

    std::optional<std::array<glm::vec3, 6>> light_probe_ambient( std::span<const std::byte> probes ) noexcept
    {
        std::array<glm::vec3, 6> sum{};
        u32 used = 0;
        const std::size_t count = std::min<std::size_t>( probes.size() / lpf::probe_bytes, brick_probes );
        for( std::size_t p = 0; p < count; ++p )
        {
            const std::byte* probe = probes.data() + p * lpf::probe_bytes;
            if( !( probe_state( probe ) > 0.0f ) )
            {
                continue;
            }
            for( std::size_t axis = 0; axis < 6; ++axis )
            {
                sum[ axis ] += irradiance_at( probe, ambient_axes[ axis ] );
            }
            ++used;
        }
        if( used == 0 )
        {
            return std::nullopt;
        }
        for( glm::vec3& v : sum )
        {
            v /= static_cast<float>( used );
        }
        return sum;
    }
}
