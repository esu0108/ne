#pragma once

// ライトプローブのテストが共有するツール: テスト用のインデックスとブリックのフォルダ、小さなボリューム、planner の索引の読み方

#include "renderer_fixture.h"

#include "ne/asset/file_assets.h"
#include "ne/asset/light_probe_file.h"
#include "ne/interop/light_probes.h"
#include "ne/render/light_probe_planner.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <optional>
#include <span>
#include <vector>

namespace ne::render::light_probe_test
{
    namespace lpf = asset::light_probe_format;

    inline lpf::volume_info make_info( glm::uvec3 counts, glm::vec3 size, const glm::mat4& world )
    {
        lpf::volume_info info = {};
        for( int axis = 0; axis < 3; ++axis )
        {
            info.counts[ axis ] = counts[ axis ];
            info.size[ axis ] = size[ axis ];
        }
        std::memcpy( info.world, &world[ 0 ][ 0 ], sizeof( info.world ) );
        return info;
    }

    // テスト用のインデックス(変換後の形)とブリックを置いたフォルダと、その読み込み
    struct probe_files
    {
        std::unique_ptr<job::scheduler> jobs = job::scheduler::create( { .worker_threads = 1 } ).value();
        test::asset_folder folder;
        std::optional<asset::asset_database> database;
        std::optional<light_probe_assets> assets;
        std::optional<light_probe_brick_assets> bricks;

        void add_volume( const guid& id, const lpf::volume_info& info, std::span<const lpf::brick_entry> entries )
        {
            folder.add( id, "light_probes", id.to_string() + ".nprobes", asset::write_light_probe_file( { .info = info, .bricks = entries }, id ) );
        }

        void add_brick( const guid& id, const asset::light_probe_brick_contents& contents )
        {
            folder.add( id, "light_probe_brick", id.to_string() + ".nbrick", asset::write_light_probe_brick( contents, id ) );
        }

        void finish()
        {
            folder.finish();
            database.emplace( asset::asset_database::load( folder.path() ).value() );
            assets.emplace( *database, *jobs );
            bricks.emplace( *database, *jobs );
        }

        light_probe_asset load( const guid& id )
        {
            light_probe_asset a = assets->load( id );
            while( a.state() == asset::asset_state::loading )
            {
                assets->update();
            }
            return a;
        }

        // 読み込み中のブリックを読み終える
        void finish_loads()
        {
            while( bricks->loading_count() > 0 )
            {
                bricks->update();
            }
        }
    };

    // 16 個(4 × 2 × 2、間隔 1。ブリック 1 つ)のプローブのボリューム。位置は x = ±0.5, ±1.5、y = ±0.5、z = ±0.5
    inline constexpr glm::vec3 box_size( 4.0f, 2.0f, 2.0f );
    inline constexpr glm::uvec3 box_counts( 4, 2, 2 );
    inline constexpr u32 box_probes = 16;

    inline light_probe_volume box( u64 key, light_probe_asset probes = {}, const glm::mat4& world = glm::mat4( 1.0f ) )
    {
        return { .key = key, .world = world, .size = box_size, .probes = std::move( probes ) };
    }

    // 太陽が真上から照らす光
    inline const light_probe_lighting noon{ .sun_direction = glm::vec3( 0.0f, -1.0f, 0.0f ), .sun_illuminance = glm::vec3( 5.0f ) };

    inline light_probe_planner::scene_state at( std::span<const lpf::static_signature> statics, bool changed,
                                         std::optional<light_probe_lighting> lighting = noon, light_probe_brick_assets* bricks = nullptr,
                                         glm::vec3 camera = glm::vec3( 0.0f ) )
    {
        // changed: 一覧を statics で作り直す(statics_reset)。そうでなければ変化なし
        return { .statics_reset = changed,
                 .statics_added = changed ? statics : std::span<const lpf::static_signature>{},
                 .lighting = lighting,
                 .camera = camera,
                 .delta_time = 1.0f,
                 .bricks = bricks };
    }

    // 間隔 1(min_spacing)、4 スロット
    inline constexpr light_probe_settings small_settings{ .max_probes = 256, .min_spacing = 1.0f, .max_updates = 4, .bounces = 2, .influence_distance = 1.0f };

    // ブリックの中の番号(x + 4 ( y + 4 z ))
    constexpr u32 local( u32 x, u32 y, u32 z ) { return x + 4 * ( y + 4 * z ); }

    // GPU と同じ並びのプローブの値(状態 state、照度のマップの先頭に番号を書いておく)
    inline std::vector<std::byte> filled_probes( u32 count, float state = 1.0f )
    {
        std::vector<std::byte> bytes( std::size_t{ count } * lpf::probe_bytes );
        for( u32 p = 0; p < count; ++p )
        {
            std::memcpy( bytes.data() + p * lpf::probe_bytes + 12, &state, 4 );
            std::memcpy( bytes.data() + p * lpf::probe_bytes + shader::light_probe_irradiance_offset, &p, 4 );
        }
        return bytes;
    }

    inline float state_of( std::span<const std::byte> bytes, u32 probe )
    {
        float state = 0.0f;
        std::memcpy( &state, bytes.data() + probe * lpf::probe_bytes + 12, 4 );
        return state;
    }

    inline u32 marker_of( std::span<const std::byte> bytes, u32 probe )
    {
        u32 marker = 0;
        std::memcpy( &marker, bytes.data() + probe * lpf::probe_bytes + shader::light_probe_irradiance_offset, 4 );
        return marker;
    }

    // このフレームにベイクするプローブの番号
    inline std::vector<u32> updated( const light_probe_planner& planner )
    {
        std::vector<u32> out;
        for( const light_probe_update& u : planner.updates() )
        {
            out.push_back( u.probe );
        }
        std::ranges::sort( out );
        return out;
    }

    template <class T>
    inline T read_index( const light_probe_planner& planner, u32 offset )
    {
        T value;
        std::memcpy( &value, planner.index().data() + offset, sizeof( T ) );
        return value;
    }

    inline shader::light_probe_header index_header( const light_probe_planner& planner ) { return read_index<shader::light_probe_header>( planner, 0 ); }

    inline shader::light_probe_volume index_volume( const light_probe_planner& planner, u32 volume )
    {
        return read_index<shader::light_probe_volume>( planner, sizeof( shader::light_probe_header ) + volume * sizeof( shader::light_probe_volume ) );
    }

    // 索引の表の値(ボリューム volume のブリック brick)
    inline u32 table_of( const light_probe_planner& planner, u32 volume, u32 brick )
    {
        return read_index<u32>( planner, index_volume( planner, volume ).table_offset + brick * 4 );
    }

    inline shader::light_probe_slot slot_of( const light_probe_planner& planner, u32 slot )
    {
        return read_index<shader::light_probe_slot>( planner, index_header( planner ).slots_offset + slot * sizeof( shader::light_probe_slot ) );
    }

    // ファイルのボリューム(4 × 2 × 2、ブリック 0)と、そのブリック
    struct box_file
    {
        guid volume;
        guid brick;
        std::vector<std::byte> probes = filled_probes( lpf::brick_probes );
        std::vector<lpf::static_signature> statics;
        std::optional<lpf::lighting_info> lighting;
        glm::mat4 world = glm::mat4( 1.0f );

        void add_to( probe_files& files ) const
        {
            lpf::brick_entry entry = {};
            entry.index = 0;
            entry.brick = brick;
            files.add_volume( volume, make_info( box_counts, box_size, world ), std::span( &entry, 1 ) );
            files.add_brick( brick, { .index = 0, .probes = probes, .statics = statics, .lighting = lighting } );
        }
    };
}
