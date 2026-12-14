#include "ne/render/local_shadows.h"

#include "ne/core/assert.h"

#include "ne/interop/light_clusters.h"
#include "ne/interop/local_shadows.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <array>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace ne::render
{
    namespace
    {
        constexpr float max_spot_face_angle = 60.0f * math::pi / 180.0f;   // これより広いスポットは 6 面で描く

        // 面の向きと上(+X, −X, +Y, −Y, +Z, −Z)
        const std::array<glm::vec3, 6> cube_directions = { glm::vec3( 1, 0, 0 ), glm::vec3( -1, 0, 0 ), glm::vec3( 0, 1, 0 ),
                                                               glm::vec3( 0, -1, 0 ), glm::vec3( 0, 0, 1 ), glm::vec3( 0, 0, -1 ) };
        const std::array<glm::vec3, 6> cube_ups = { glm::vec3( 0, 1, 0 ), glm::vec3( 0, 1, 0 ), glm::vec3( 0, 0, 1 ),
                                                        glm::vec3( 0, 0, -1 ), glm::vec3( 0, 1, 0 ), glm::vec3( 0, 1, 0 ) };

        struct face_basis
        {
            glm::vec3 direction = glm::vec3( 0.0f, 0.0f, -1.0f );
            glm::vec3 up = glm::vec3( 0.0f, 1.0f, 0.0f );
            float tan_half = 1.0f;   // 余白を含めた画角の半分の tan
            float near_z = 0.01f;
            float far_z = 1.0f;
        };

        face_basis basis_of( const local_light& light, bool cube, u32 face, u32 resolution )
        {
            face_basis b;
            if( cube )
            {
                b.direction = cube_directions[ face ];
                b.up = cube_ups[ face ];
                b.tan_half = 1.0f;
            }
            else
            {
                b.direction = glm::normalize( light.direction );
                b.up = std::abs( b.direction.y ) > 0.99f ? glm::vec3( 0, 0, 1 ) : glm::vec3( 0, 1, 0 );
                b.tan_half = std::tan( std::clamp( light.outer_angle, 1e-3f, max_spot_face_angle ) );
            }
            // 外側に guard_texels ずつ余分に描く(PCF が面の外を読んでも、隣の区画にならない)
            const float inner = static_cast<float>( resolution - 2 * local_shadow_planner::guard_texels );
            b.tan_half *= static_cast<float>( resolution ) / std::max( inner, 1.0f );
            b.far_z = std::max( light.range, 1e-2f );
            b.near_z = std::max( b.far_z * 0.002f, 0.01f );
            b.far_z = std::max( b.far_z, b.near_z * 2.0f );
            return b;
        }

        bool sphere_outside( const math::frustum& frustum, const glm::vec3& center, float radius ) noexcept
        {
            for( const glm::vec4& plane : frustum.planes )
            {
                if( glm::dot( glm::vec3( plane ), center ) + plane.w < -radius )
                {
                    return true;
                }
            }
            return false;
        }

        // 点の集まり(凸包)が、どれか1つの平面の外側にすべてあれば重ならない
        bool points_outside( const math::frustum& frustum, std::span<const glm::vec3> points ) noexcept
        {
            for( const glm::vec4& plane : frustum.planes )
            {
                bool all_outside = true;
                for( const glm::vec3& p : points )
                {
                    if( glm::dot( glm::vec3( plane ), p ) + plane.w >= 0.0f )
                    {
                        all_outside = false;
                        break;
                    }
                }
                if( all_outside )
                {
                    return true;
                }
            }
            return false;
        }

        bool same_light( const local_light& a, const local_light& b ) noexcept
        {
            return a.position == b.position && a.range == b.range && a.direction == b.direction && a.inner_angle == b.inner_angle &&
                   a.outer_angle == b.outer_angle;
        }
    }

    // =========================================================================
    // shadow_atlas
    // =========================================================================

    void shadow_atlas::reset( u32 tile_size, u32 min_tile )
    {
        NE_ASSERT( std::has_single_bit( tile_size ) && std::has_single_bit( min_tile ) && min_tile <= tile_size );
        m_size = tile_size;
        m_min_size = min_tile;
        m_free.assign( level_of( min_tile ) + 1, {} );
        m_free[ 0 ].push_back( glm::uvec2( 0 ) );
    }

    u32 shadow_atlas::level_of( u32 tile_size ) const noexcept
    {
        return static_cast<u32>( std::countr_zero( m_size ) - std::countr_zero( tile_size ) );
    }

    shadow_tile shadow_atlas::allocate( u32 tile_size )
    {
        if( m_size == 0 )
        {
            return {};
        }
        tile_size = std::clamp( std::bit_floor( std::max( tile_size, 1u ) ), m_min_size, m_size );
        const u32 level = level_of( tile_size );
        // 空きのある一番小さい段(大きい区画)を探し、要る大きさまで4つに分ける
        u32 found = level + 1;
        for( u32 l = level + 1; l-- > 0; )
        {
            if( !m_free[ l ].empty() )
            {
                found = l;
                break;
            }
        }
        if( found > level )
        {
            return {};
        }
        glm::uvec2 block = m_free[ found ].back();
        m_free[ found ].pop_back();
        for( u32 l = found; l < level; ++l )
        {
            const u32 half = m_size >> ( l + 1 );
            // 左上を使い続け、残りの3つを次の段の空きにする
            m_free[ l + 1 ].push_back( block + glm::uvec2( half, half ) );
            m_free[ l + 1 ].push_back( block + glm::uvec2( 0, half ) );
            m_free[ l + 1 ].push_back( block + glm::uvec2( half, 0 ) );
        }
        return { block.x, block.y, tile_size };
    }

    void shadow_atlas::release( shadow_tile tile )
    {
        if( !tile || m_size == 0 )
        {
            return;
        }
        glm::uvec2 block( tile.x, tile.y );
        u32 level = level_of( tile.size );
        // 兄弟の3つも空いていれば、親の区画に戻す
        while( level > 0 )
        {
            const u32 tile_size = m_size >> level;
            const glm::uvec2 parent( block.x & ~( 2 * tile_size - 1 ), block.y & ~( 2 * tile_size - 1 ) );
            std::vector<glm::uvec2>& list = m_free[ level ];
            u32 siblings = 0;
            for( const glm::uvec2 offset : { glm::uvec2( 0, 0 ), glm::uvec2( tile_size, 0 ), glm::uvec2( 0, tile_size ), glm::uvec2( tile_size, tile_size ) } )
            {
                const glm::uvec2 sibling = parent + offset;
                if( sibling != block && std::find( list.begin(), list.end(), sibling ) != list.end() )
                {
                    ++siblings;
                }
            }
            if( siblings < 3 )
            {
                break;
            }
            std::erase_if( list, [ & ]( const glm::uvec2& b ) {
                return b.x >= parent.x && b.x < parent.x + 2 * tile_size && b.y >= parent.y && b.y < parent.y + 2 * tile_size;
            } );
            block = parent;
            --level;
        }
        m_free[ level ].push_back( block );
    }

    u64 shadow_atlas::free_area() const noexcept
    {
        u64 area = 0;
        for( u32 l = 0; l < m_free.size(); ++l )
        {
            const u64 byte_size = m_size >> l;
            area += byte_size * byte_size * m_free[ l ].size();
        }
        return area;
    }

    // =========================================================================
    // local_shadow_planner
    // =========================================================================

    struct local_shadow_planner::impl
    {
        struct face_state
        {
            glm::mat4 view_projection = glm::mat4( 1.0f );
            math::frustum frustum = {};
            std::array<glm::vec3, 5> corners = {};   // 光の位置と、遠い面の4隅(カメラの視錐台との重なりを調べる)
            shadow_tile tile;
            float texel_size = 0.0f;
            bool static_valid = false;    // 静的な物の深度(static_cache)
            bool dynamic_valid = false;   // アトラスの中身
            bool drawn = false;           // 区画を取ってから一度でも描いた
        };

        struct cached_light
        {
            local_light light;
            u32 resolution = 0;
            u32 face_count = 0;
            float priority = 0.0f;
            std::array<face_state, 6> faces = {};
        };

        struct candidate
        {
            u32 index = 0;          // gpu_lights() の番号
            float priority = 0.0f;  // 画面の上の大きさ
            float coverage = 0.0f;  // 解像度を決める値
        };

        void reset_atlas( const local_shadow_settings& settings );
        void check_targets( const local_shadow_targets& targets, const local_shadow_settings& settings );
        void collect_candidates( std::span<const local_light> lights, const local_shadow_camera& camera, const local_shadow_settings& settings );
        void release_unused( std::span<const local_light> lights, const local_shadow_settings& settings );
        void allocate_lights( std::span<const local_light> lights, const local_shadow_settings& settings );
        bool allocate_faces( cached_light& cached, u32 resolution );
        void release_faces( cached_light& cached );
        void place_faces( cached_light& cached );
        void mark_changes( std::span<const gpu_scene::instance_change> changes, const local_shadow_settings& settings );
        void choose_updates( std::span<const local_light> lights, const local_shadow_camera& camera, const local_shadow_settings& settings );
        u32 target_resolution( const candidate& c, const cached_light* cached, const local_shadow_settings& settings ) const noexcept;

        shadow_atlas m_atlas;
        u32 m_atlas_size = 0;
        u32 m_min_resolution = 0;
        bool m_static_cache = false;
        std::unordered_map<u32, cached_light> m_lights;   // 鍵は local_light::shadow_key
        std::vector<candidate> m_candidates;              // 影を描く光(優先の順)
        std::vector<std::pair<u32, u32>> m_pending;       // 前のフレームに描いた面(鍵, 面)
        u64 m_expected_writes = 0;                         // 前のフレームの描画が残っていれば、この writes になる
        bool m_expect_write = false;

        std::vector<u32> m_entries;
        std::vector<local_shadow_face> m_faces;
        std::vector<local_shadow_update> m_updates;
        local_shadow_statistics m_statistics;

        void plan( std::span<const local_light> lights, const local_shadow_camera& camera, std::span<const gpu_scene::instance_change> changes,
                   const local_shadow_targets& targets, const local_shadow_settings& settings );
    };

    bool local_shadow_planner::uses_cube( const local_light& light ) noexcept
    {
        return !light.spot() || light.outer_angle > max_spot_face_angle;
    }

    glm::mat4 local_shadow_planner::face_view_projection( const local_light& light, bool cube, u32 face, u32 resolution, float* texel_size )
    {
        const face_basis b = basis_of( light, cube, face, resolution );
        const glm::mat4 view = glm::lookAt( light.position, light.position + b.direction, b.up );
        const glm::mat4 projection = math::perspective_reversed_z( 2.0f * std::atan( b.tan_half ), 1.0f, b.near_z, b.far_z );
        if( texel_size != nullptr )
        {
            *texel_size = 2.0f * b.tan_half / static_cast<float>( resolution );
        }
        return projection * view;
    }

    local_shadow_planner::local_shadow_planner() : m_impl( std::make_unique<impl>() ) {}
    local_shadow_planner::~local_shadow_planner() = default;

    void local_shadow_planner::plan( const local_lights& lights, const local_shadow_camera& camera,
                                     std::span<const gpu_scene::instance_change> changes, const local_shadow_targets& targets,
                                     const local_shadow_settings& settings )
    {
        m_impl->plan( lights.gpu_lights(), camera, changes, targets, settings );
    }

    std::span<const u32> local_shadow_planner::light_entries() const noexcept { return m_impl->m_entries; }
    std::span<const local_shadow_face> local_shadow_planner::faces() const noexcept { return m_impl->m_faces; }
    std::span<const local_shadow_update> local_shadow_planner::updates() const noexcept { return m_impl->m_updates; }
    const local_shadow_statistics& local_shadow_planner::statistics() const noexcept { return m_impl->m_statistics; }

    void local_shadow_planner::impl::plan( std::span<const local_light> lights, const local_shadow_camera& camera,
                                     std::span<const gpu_scene::instance_change> changes, const local_shadow_targets& targets,
                                     const local_shadow_settings& settings )
    {
        m_statistics = {};
        if( settings.atlas_size != m_atlas_size || settings.min_resolution != m_min_resolution || settings.static_cache != m_static_cache )
        {
            reset_atlas( settings );
        }
        check_targets( targets, settings );
        collect_candidates( lights, camera, settings );
        release_unused( lights, settings );
        allocate_lights( lights, settings );
        mark_changes( changes, settings );
        choose_updates( lights, camera, settings );
        m_expect_write = !m_updates.empty();
        m_expected_writes = targets.atlas_writes + 1;
    }

    void local_shadow_planner::impl::reset_atlas( const local_shadow_settings& settings )
    {
        m_atlas_size = settings.atlas_size;
        m_min_resolution = settings.min_resolution;
        m_static_cache = settings.static_cache;
        m_atlas.reset( std::bit_floor( std::max( settings.atlas_size, 1u ) ),
                       std::bit_floor( std::clamp( settings.min_resolution, 4u * guard_texels, std::max( settings.atlas_size, 1u ) ) ) );
        m_lights.clear();
        m_pending.clear();
        m_expect_write = false;
    }

    // アトラスの中身が前のフレームの計画どおりか(作り直した・捨てた・描いたはずのフレームが残らなかった)
    void local_shadow_planner::impl::check_targets( const local_shadow_targets& targets, const local_shadow_settings& settings )
    {
        if( m_expect_write && targets.atlas_writes != m_expected_writes )
        {
            for( const auto& [ key, face ] : m_pending )
            {
                if( const auto it = m_lights.find( key ); it != m_lights.end() )
                {
                    face_state& f = it->second.faces[ face ];
                    f.static_valid = false;
                    f.dynamic_valid = false;
                    f.drawn = false;
                }
            }
        }
        m_pending.clear();
        m_expect_write = false;
        for( auto& entry : m_lights )
        {
            cached_light& cached = entry.second;
            for( u32 f = 0; f < cached.face_count; ++f )
            {
                face_state& face = cached.faces[ f ];
                if( !targets.atlas_valid )
                {
                    face.dynamic_valid = false;
                    face.drawn = false;
                }
                if( settings.static_cache && !targets.cache_valid )
                {
                    face.static_valid = false;
                }
            }
        }
    }

    // 影を落とすマークがあり、範囲が視錐台に入る光を、画面の上の大きさの順に max_lights 個
    void local_shadow_planner::impl::collect_candidates( std::span<const local_light> lights, const local_shadow_camera& camera,
                                                   const local_shadow_settings& settings )
    {
        m_candidates.clear();
        const math::frustum frustum = math::extract_frustum( camera.view_projection );
        const std::size_t count = lights.size();   // gpu_lights()
        std::unordered_set<u32> keys;
        for( u32 i = 0; i < count; ++i )
        {
            const local_light& light = lights[ i ];
            if( !light.cast_shadows || light.range <= 0.0f || sphere_outside( frustum, light.position, light.range ) )
            {
                continue;
            }
            if( !keys.insert( light.shadow_key ).second )
            {
                continue;   // 同じ鍵の2つ目(使い回せないので影なし)
            }
            const float distance = std::max( glm::length( light.position - camera.position ), 1e-3f );
            const float coverage = light.range * camera.projection_y / distance;
            m_candidates.push_back( { i, coverage, coverage } );
        }
        m_statistics.candidates = static_cast<u32>( m_candidates.size() );
        std::ranges::stable_sort( m_candidates, std::greater{}, &candidate::priority );
        const u32 max_lights = std::min( settings.max_lights, shader::max_local_shadow_faces / 6 );
        if( m_candidates.size() > max_lights )
        {
            m_candidates.resize( max_lights );
        }
    }

    u32 local_shadow_planner::impl::target_resolution( const candidate& c, const cached_light* cached, const local_shadow_settings& settings ) const noexcept
    {
        const float min_size = static_cast<float>( m_atlas.min_size() );
        const float max_size = static_cast<float>( std::clamp( std::bit_floor( std::max( settings.max_resolution, 1u ) ), m_atlas.min_size(), m_atlas.size() ) );
        const float wanted = std::clamp( max_size * c.coverage * settings.resolution_scale, min_size, max_size );
        const u32 target = std::bit_floor( static_cast<u32>( wanted ) );
        // 小さくするのは、今の大きさの 0.35 倍を下回ってから(境目で行き来しない)
        if( cached != nullptr && cached->resolution > target && wanted > static_cast<float>( cached->resolution ) * 0.35f &&
            cached->resolution <= static_cast<u32>( max_size ) )
        {
            return cached->resolution;
        }
        return std::max( target, m_atlas.min_size() );
    }

    // 選ばれなかった光は区画を返して忘れる。光が変わったら描き直し、大きさが変わったら区画を取り直す
    void local_shadow_planner::impl::release_unused( std::span<const local_light> lights, const local_shadow_settings& settings )
    {
        std::unordered_set<u32> selected;
        for( const candidate& c : m_candidates )
        {
            selected.insert( lights[ c.index ].shadow_key );
        }
        for( auto it = m_lights.begin(); it != m_lights.end(); )
        {
            if( !selected.contains( it->first ) )
            {
                release_faces( it->second );
                it = m_lights.erase( it );
            }
            else
            {
                ++it;
            }
        }
        for( const candidate& c : m_candidates )
        {
            const local_light& light = lights[ c.index ];
            const auto it = m_lights.find( light.shadow_key );
            if( it == m_lights.end() )
            {
                continue;
            }
            cached_light& cached = it->second;
            cached.priority = c.priority;
            const bool cube_changed = uses_cube( light ) != ( cached.face_count == 6 );
            if( cube_changed || target_resolution( c, &cached, settings ) != cached.resolution )
            {
                release_faces( cached );
                cached.light = light;
            }
            else if( !same_light( light, cached.light ) )
            {
                cached.light = light;
                place_faces( cached );   // 区画はそのままで、行列を作り直して全部描き直す
            }
        }
    }

    void local_shadow_planner::impl::release_faces( cached_light& cached )
    {
        for( u32 f = 0; f < cached.face_count; ++f )
        {
            m_atlas.release( cached.faces[ f ].tile );
        }
        cached.faces = {};
        cached.face_count = 0;
        cached.resolution = 0;
    }

    bool local_shadow_planner::impl::allocate_faces( cached_light& cached, u32 resolution )
    {
        const u32 count = uses_cube( cached.light ) ? 6u : 1u;
        std::array<shadow_tile, 6> tiles = {};
        for( u32 f = 0; f < count; ++f )
        {
            tiles[ f ] = m_atlas.allocate( resolution );
            if( !tiles[ f ] )
            {
                for( u32 g = 0; g < f; ++g )
                {
                    m_atlas.release( tiles[ g ] );
                }
                return false;
            }
        }
        cached.faces = {};
        cached.face_count = count;
        cached.resolution = resolution;
        for( u32 f = 0; f < count; ++f )
        {
            cached.faces[ f ].tile = tiles[ f ];
        }
        place_faces( cached );
        return true;
    }

    // 面の行列と、重なりを調べる形を求める。中身は描き直すまで使わない
    void local_shadow_planner::impl::place_faces( cached_light& cached )
    {
        const bool cube = cached.face_count == 6;
        for( u32 f = 0; f < cached.face_count; ++f )
        {
            face_state& face = cached.faces[ f ];
            face.view_projection = face_view_projection( cached.light, cube, f, face.tile.size, &face.texel_size );
            face.frustum = math::extract_frustum( face.view_projection );
            const face_basis b = basis_of( cached.light, cube, f, face.tile.size );
            const glm::vec3 right = glm::normalize( glm::cross( b.direction, b.up ) );
            const glm::vec3 up = glm::cross( right, b.direction );
            const glm::vec3 center = cached.light.position + b.direction * b.far_z;
            const glm::vec3 r = right * ( b.far_z * b.tan_half );
            const glm::vec3 u = up * ( b.far_z * b.tan_half );
            face.corners = { cached.light.position, center - r - u, center + r - u, center - r + u, center + r + u };
            face.static_valid = false;
            face.dynamic_valid = false;
            face.drawn = false;   // 前の中身は前の行列のもの
        }
    }

    // 優先の順に区画を取る。足りなければ小さくし、それでも足りなければ優先の低い光の区画を返してもらう
    void local_shadow_planner::impl::allocate_lights( std::span<const local_light> lights, const local_shadow_settings& settings )
    {
        for( const candidate& c : m_candidates )
        {
            const local_light& light = lights[ c.index ];
            cached_light& cached = m_lights[ light.shadow_key ];
            cached.priority = c.priority;
            if( cached.face_count > 0 )
            {
                continue;
            }
            cached.light = light;
            const u32 target = target_resolution( c, nullptr, settings );
            bool placed = false;
            while( !placed )
            {
                for( u32 resolution = target; resolution >= m_atlas.min_size() && !placed; resolution /= 2 )
                {
                    placed = allocate_faces( cached, resolution );
                }
                if( placed )
                {
                    break;
                }
                // 区画を持つ、これより優先の低い光のうち一番低いもの
                cached_light* victim = nullptr;
                for( auto& entry : m_lights )
                {
                    cached_light& other = entry.second;
                    if( &other != &cached && other.face_count > 0 && other.priority < c.priority &&
                        ( victim == nullptr || other.priority < victim->priority ) )
                    {
                        victim = &other;
                    }
                }
                if( victim == nullptr )
                {
                    break;
                }
                release_faces( *victim );
            }
            if( !placed )
            {
                ++m_statistics.dropped;
            }
        }
    }

    // 影を落とす物が変わった面を描き直す(静的な物なら静的なレイヤーも)
    void local_shadow_planner::impl::mark_changes( std::span<const gpu_scene::instance_change> changes, const local_shadow_settings& settings )
    {
        for( const gpu_scene::instance_change& change : changes )
        {
            if( ( change.flags & shader::instance_flag_cast_shadows ) == 0 )
            {
                continue;
            }
            const bool is_static = settings.static_cache && ( change.flags & shader::instance_flag_static ) != 0;
            for( auto& entry : m_lights )
            {
                cached_light& cached = entry.second;
                if( cached.face_count == 0 ||
                    glm::length( change.center - cached.light.position ) > cached.light.range + change.radius )
                {
                    continue;
                }
                for( u32 f = 0; f < cached.face_count; ++f )
                {
                    face_state& face = cached.faces[ f ];
                    if( sphere_outside( face.frustum, change.center, change.radius ) )
                    {
                        continue;
                    }
                    face.dynamic_valid = false;
                    if( is_static )
                    {
                        face.static_valid = false;
                    }
                }
            }
        }
    }

    // GPU に渡す並びを作り、描き直す面を選ぶ(まだ一度も描いていない面 → 優先の高い光の順に max_updates まで)
    void local_shadow_planner::impl::choose_updates( std::span<const local_light> lights, const local_shadow_camera& camera,
                                               const local_shadow_settings& settings )
    {
        m_entries.assign( lights.size(), shader::invalid_index );
        m_faces.clear();
        m_updates.clear();
        const math::frustum frustum = math::extract_frustum( camera.view_projection );

        struct wanted
        {
            u32 face = 0;
            u32 key = 0;
            u32 index = 0;   // 光の面の番号
            bool drawn = false;
            float priority = 0.0f;
        };
        std::vector<wanted> requests;
        for( const candidate& c : m_candidates )
        {
            const local_light& light = lights[ c.index ];
            cached_light& cached = m_lights.at( light.shadow_key );
            if( cached.face_count == 0 )
            {
                continue;
            }
            ++m_statistics.lights;
            const u32 first = static_cast<u32>( m_faces.size() );
            m_entries[ c.index ] = first | ( cached.face_count == 6 ? shader::local_shadow_cube : 0u );
            for( u32 f = 0; f < cached.face_count; ++f )
            {
                face_state& face = cached.faces[ f ];
                m_faces.push_back( { .view_projection = face.view_projection,
                                     .tile = face.tile,
                                     .texel_size = face.texel_size,
                                     .ready = face.drawn,
                                     .light = c.index,
                                     .light_position = cached.light.position } );
                const bool stale = !face.dynamic_valid || ( settings.static_cache && !face.static_valid );
                if( stale && !points_outside( frustum, face.corners ) )
                {
                    requests.push_back( { first + f, light.shadow_key, f, face.drawn, c.priority } );
                }
            }
        }
        m_statistics.faces = static_cast<u32>( m_faces.size() );

        std::ranges::stable_sort( requests, []( const wanted& a, const wanted& b ) {
            if( a.drawn != b.drawn )
            {
                return !a.drawn;
            }
            return a.priority > b.priority;
        } );
        const std::size_t count = std::min<std::size_t>( requests.size(), settings.max_updates );
        for( std::size_t i = 0; i < count; ++i )
        {
            const wanted& w = requests[ i ];
            face_state& face = m_lights.at( w.key ).faces[ w.index ];
            const bool static_layer = settings.static_cache && !face.static_valid;
            m_updates.push_back( { w.face, static_layer } );
            face.static_valid = true;
            face.dynamic_valid = true;
            face.drawn = true;
            m_faces[ w.face ].ready = true;
            m_pending.emplace_back( w.key, w.index );
        }
        // 面の並びの順に描く(結果は同じで、記録が読みやすい)
        std::ranges::sort( m_updates, {}, &local_shadow_update::face );
        m_statistics.updates = static_cast<u32>( m_updates.size() );
        m_statistics.pending = static_cast<u32>( requests.size() - count );
    }
}
