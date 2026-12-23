#include "ne/terrain/gpu_shallow_water.h"

#include "ne/core/assert.h"
#include "ne/core/log.h"
#include "ne/rhi/command_context.h"
#include "ne/rhi/device.h"
#include "ne/rhi/unique_handle.h"

#include "interop/shallow_water.h"
#include "water_snapshot_reader.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstring>
#include <string_view>

namespace ne::terrain
{
    using render::render_graph;
    using render::rg_access;
    using render::rg_buffer;
    using render::rg_builder;
    using render::rg_context;

    namespace
    {
        constexpr rhi::buffer_usage storage_usage = rhi::buffer_usage::shader_resource | rhi::buffer_usage::unordered_access;
        constexpr u32 cells = shader::shallow_water_tile_cells;
        constexpr u32 tile_edge = shader::shallow_water_tile;   // タイルの縁の面の数
        constexpr u32 warm_up_shore_scale = 8;                  // 先回しの間の、描く側のための値を作り直す間隔の倍率

        // 枠ごとのバッファ(u0〜u8 の順)
        enum slot_buffer : u32
        {
            depth_buffer,
            east_buffer,
            south_buffer,
            east_old_buffer,
            south_old_buffer,
            limit_buffer,
            west_buffer,
            north_buffer,
            status_buffer,
            wet_buffer,     // 描く側のための値: サンプルの水面と水際までの距離
            shore_buffer,   // 水際までの距離と近くの水面
            slot_buffer_count,
        };

        constexpr std::array<std::string_view, slot_buffer_count> slot_buffer_names = {
            "ne.shallow_water.depth", "ne.shallow_water.east",  "ne.shallow_water.south", "ne.shallow_water.east_old", "ne.shallow_water.south_old",
            "ne.shallow_water.limit", "ne.shallow_water.west", "ne.shallow_water.north", "ne.shallow_water.status",
            "ne.shallow_water.wet",   "ne.shallow_water.shore" };

        // 枠 1 つあたりのバイト数
        constexpr u64 slot_bytes( u32 buffer ) noexcept
        {
            return buffer == status_buffer ? sizeof( shader::shallow_water_tile_status )
                   : buffer == wet_buffer ? u64( cells ) * sizeof( shader::shallow_water_wet )
                   : buffer == shore_buffer ? u64( cells ) * sizeof( shader::shallow_water_shore )
                   : buffer == west_buffer || buffer == north_buffer ? u64( tile_edge ) * 4u
                                                                      : u64( cells ) * 4u;
        }

        // 1 グループ = list の 1 つ
        void dispatch_list( rhi::command_context& commands, u32 count )
        {
            const u32 x = std::min( count, shader::shallow_water_max_groups_x );
            const u32 y = ( count + shader::shallow_water_max_groups_x - 1 ) / shader::shallow_water_max_groups_x;
            commands.dispatch( x, y, 1 );
        }

        template <typename T>
        std::span<const std::byte> bytes_of( const std::vector<T>& values )
        {
            return std::as_bytes( std::span( values ) );
        }

        // 中身を CPU から送るバッファ(足りなければ大きくする)
        struct upload_buffer
        {
            rhi::unique_buffer buffer;
            u64 capacity = 0;
        };

        // タイルの状態の読み戻し(フレームごと。frame_number() % frames_in_flight)
        struct status_readback
        {
            rhi::unique_buffer buffer;
            u64 capacity = 0;
            bool pending = false;
            float seconds = 0.0f;          // そのフレームに進めた時間
            std::vector<u32> tiles;        // そのとき起きていたタイル
            std::vector<u32> slots;        // その枠
            std::vector<u32> generations;  // 枠を貸した回数(貸し直した枠の結果は使わない)
            std::vector<u32> wakes;        // 枠を起こした回数(起こす前のステップの結果では眠らせない)
            std::vector<u32> shore_tiles;  // 描く側のための値を作り直したタイルと、その枠・枠を貸した回数
            std::vector<u32> shore_slots;
            std::vector<u32> shore_generations;
        };

        // 1 フレームに進めるステップ
        struct step_plan
        {
            u32 steps = 0;
            float dt = 0.0f;
        };

        // このフレームのパスが使うバッファ(グラフに取り込んだもの。同じバッファは同じ rg_buffer、パスの順は足した順)
        struct frame_buffers
        {
            std::array<rg_buffer, slot_buffer_count> slots;
            std::array<rg_buffer, slot_buffer_count> previous;   // 大きくする前(このフレームでコピーする。無ければ無効)
            rg_buffer table;
            rg_buffer awake;
            rg_buffer fresh;
            rg_buffer live;
            rg_buffer shore;        // 描く側のための値を作り直すタイル(作り直すフレームだけ)
            rg_buffer sources;
            rg_buffer source_ranges;
            rg_buffer fixed;
            rg_buffer edges;
            rg_buffer fall_list;    // 滝の面を探すフレームだけ
            rg_buffer fall_count;
            rg_buffer heights;
        };

        enum class stage_kind : u8
        {
            step,
            falls,   // 滝の面(u11・u12)も書く
        };
    }

    struct gpu_shallow_water::impl
    {
        impl( rhi::device& owner, u32 samples_x, u32 samples_z, float sample_spacing, const shallow_water_settings& water_settings )
            : device( owner ), settings( water_settings ), tiles( samples_x, samples_z ), spacing( sample_spacing ),
              snapshots( owner, tiles.tile_count(), water_settings.wet_depth )
        {
            source_range_data.assign( std::size_t( tiles.tile_count() ) * 2, 0 );
        }

        // ---- 状態 ----
        rhi::device& device;
        shallow_water_settings settings;
        water_tiles tiles;
        float spacing = 1.0f;
        glm::vec2 origin = { 0.0f, 0.0f };
        gpu_shallow_water_statistics statistics;
        double outflow = 0.0;

        // 湧く所(タイルの番号の順)と、水面を保つサンプル
        std::vector<shader::shallow_water_source> source_data;
        std::vector<u32> source_range_data;   // タイルごとに始め、数
        float source_scale = 1.0f;
        bool sources_dirty = true;
        std::vector<u32> fixed_bits;          // 空なら海が無い
        float fixed_level = 0.0f;
        bool fixed_dirty = true;
        std::vector<shader::shallow_water_edge> edge_data;   // 地図の縁の外の水(空なら無し)
        float edge_distance = 0.0f;
        bool edges_dirty = true;
        // 初めの水深(reset の後に送る): 枠の番号と、枠ごとの cells 個の水深を続けて並べたもの
        std::vector<u32> fill_slots;
        std::vector<float> fill_depths;

        // 時間
        float pending_time = 0.0f;   // まだ進めていない時間(秒)
        float warm_up = 0.0f;        // 先回しの残り(秒)
        u32 warm_up_steps = 32;
        bool has_frame = false;
        u64 frame = 0;

        // このフレームに送る並び(パスを記録し終えるまで変えない)
        std::vector<u32> table_data;
        std::vector<u32> sent_table;   // 最後に送った表
        std::vector<u32> awake_data;
        std::vector<u32> fresh_data;
        std::vector<u32> live_data;    // 滝の面を探すフレームだけ
        std::vector<u32> shore_data;   // 描く側のための値を作り直すタイル(作り直すフレームだけ)

        // 描く側のための値(wet・shore)
        drawn_water_settings drawn;
        std::vector<u8> shore_dirty;   // タイルごと: 作り直す(水が変わったタイルとその隣)
        bool shore_all = true;         // 持っているタイル全部を作り直す(作り方・海・初めの水が変わった)
        bool shore_made = false;       // 一度でも作った
        u64 shore_frame = 0;           // 最後に作り直したフレーム
        // 水際が動いたタイル(shore_moved_since())
        std::vector<float> shore_moved;    // タイルごと: 前に知らせてから動いた量(1 で知らせる)
        std::vector<u64> shore_serial;     // タイルごと: 最後に知らせた番号(0 なら無し)
        std::vector<u32> shore_moves;      // タイルごと: 知らせた回数(調べる用)
        u64 shore_last_serial = 0;

        // GPU のバッファ
        u32 capacity = 0;   // 枠の数
        std::array<rhi::unique_buffer, slot_buffer_count> buffers;
        std::array<rhi::unique_buffer, slot_buffer_count> previous;
        u32 previous_capacity = 0;
        upload_buffer table;
        upload_buffer awake_list;
        upload_buffer fresh_list;
        upload_buffer live_list;
        upload_buffer shore_list;
        // 一度だけ送る大きなもの(初期データ付きで作る。フレームの一時領域 8 MB を使わない。地図全体の海かどうかの表は 3 MB、初めの水深は 15 MB ほど)
        rhi::unique_buffer sources;
        rhi::unique_buffer source_ranges;
        rhi::unique_buffer fixed;
        rhi::unique_buffer edges;
        rhi::unique_buffer fill_source;   // 初めの水深(fill のパスで枠へコピーする。次のフレームで手放す)
        std::array<status_readback, rhi::frames_in_flight> readbacks;

        // 滝
        water_fall_settings fall_settings;
        rhi::unique_buffer fall_list;      // shallow_water_fall × fall_capacity
        rhi::unique_buffer fall_count;     // uint
        rhi::unique_buffer fall_readback;  // 数(先頭 16 バイト)+ 面の並び
        u32 fall_capacity = 0;
        bool fall_pending = false;
        u64 fall_frame = 0;
        bool falls_found = false;          // 一度でも探した
        std::vector<waterfall> falls;
        u64 falls_version = 0;

        water_snapshot_reader snapshots;   // 水深のスナップショット(ゲームの判定用)

        // 水面を描くノードのフラグ
        water_node_mask mask;
        u64 mask_version = ~0ull;

        // 水深の読み戻し(デバッグ)
        bool capture_requested = false;
        rhi::unique_buffer capture_buffer;
        std::vector<u32> capture_slots;   // タイルごとの枠(読み戻したとき)
        bool capture_pending = false;
        u64 capture_frame = 0;

        // ---- バッファ ----
        rhi::unique_buffer create( u64 bytes, rhi::buffer_usage usage, std::string_view name, rhi::memory_type memory = rhi::memory_type::gpu,
                                   std::span<const std::byte> data = {} )
        {
            auto created = device.create_buffer( { .size = std::max<u64>( bytes, 16 ), .usage = usage, .memory = memory, .debug_name = name }, data );
            if( !created )
            {
                log_error( "浅い水のバッファ {} を作成できません: {}", name, created.error().message );
                return {};
            }
            return rhi::unique_buffer( device, created.value() );
        }

        bool reserve( upload_buffer& target, u64 bytes, std::string_view name )
        {
            if( target.buffer && bytes <= target.capacity )
            {
                return true;
            }
            const u64 size = std::max<u64>( std::bit_ceil( std::max<u64>( bytes, 256 ) ), target.capacity * 2 );
            target.buffer = create( size, rhi::buffer_usage::shader_resource, name );
            target.capacity = target.buffer ? size : 0;
            return static_cast<bool>( target.buffer );
        }

        // 中身を初期データにして作り直す(copy キューで送る。空なら 16 バイトの空のバッファ)
        template <typename T>
        bool recreate( rhi::unique_buffer& target, const std::vector<T>& values, std::string_view name )
        {
            target = create( u64( values.size() ) * sizeof( T ), rhi::buffer_usage::shader_resource, name, rhi::memory_type::gpu, bytes_of( values ) );
            return static_cast<bool>( target );
        }

        // 湧く所・海かどうかの表・縁の外の水面が変わっていれば作り直す
        bool send_settings()
        {
            if( sources_dirty || !sources || !source_ranges )
            {
                if( !recreate( sources, source_data, "ne.shallow_water.sources" ) || !recreate( source_ranges, source_range_data, "ne.shallow_water.source_ranges" ) )
                {
                    return false;
                }
                sources_dirty = false;
            }
            if( fixed_dirty || !fixed )
            {
                if( !recreate( fixed, fixed_bits, "ne.shallow_water.fixed" ) )
                {
                    return false;
                }
                fixed_dirty = false;
            }
            if( edges_dirty || !edges )
            {
                if( !recreate( edges, edge_data, "ne.shallow_water.edges" ) )
                {
                    return false;
                }
                edges_dirty = false;
            }
            return true;
        }

        // 枠を slots 個まで持てるように(前の中身は upload のパスでコピーする)
        bool reserve_slots( u32 count )
        {
            if( previous[ 0 ] && previous_capacity == 0 )
            {
                previous = {};   // 前のフレームでコピーした
            }
            if( capacity >= count && buffers[ 0 ] )
            {
                return true;
            }
            const u32 grown = std::max( { std::bit_ceil( std::max( count, 64u ) ), capacity * 2 } );
            std::array<rhi::unique_buffer, slot_buffer_count> created;
            for( u32 b = 0; b < slot_buffer_count; ++b )
            {
                created[ b ] = create( slot_bytes( b ) * grown, storage_usage, slot_buffer_names[ b ] );
                if( !created[ b ] )
                {
                    return false;
                }
            }
            if( buffers[ 0 ] )
            {
                previous = std::move( buffers );
                previous_capacity = capacity;
            }
            buffers = std::move( created );
            capacity = grown;
            return true;
        }

        bool reserve_falls()
        {
            if( fall_capacity == fall_settings.capacity && fall_list )
            {
                return true;
            }
            const u64 bytes = u64( fall_settings.capacity ) * sizeof( shader::shallow_water_fall );
            fall_list = create( bytes, storage_usage, "ne.shallow_water.falls" );
            fall_count = create( 16, storage_usage, "ne.shallow_water.fall_count" );
            fall_readback = create( 16 + bytes, rhi::buffer_usage::none, "ne.shallow_water.fall_readback", rhi::memory_type::readback );
            fall_capacity = fall_list && fall_count && fall_readback ? fall_settings.capacity : 0;
            return fall_capacity > 0;
        }

        // ---- フレームの始め: 読み戻した結果 ----

        // 前に同じ読み戻しを使ったフレーム(GPU は終えている)のタイルの状態を、今もそのタイルを持っている枠に入れ、眠らせる
        void collect_status( float seconds )
        {
            status_readback& readback = readbacks[ device.frame_number() % rhi::frames_in_flight ];
            if( readback.pending )
            {
                readback.pending = false;
                const std::byte* data = device.mapped_data( readback.buffer.get() );
                std::vector<u32> settled;
                double drain = 0.0;
                for( std::size_t i = 0; data != nullptr && i < readback.tiles.size(); ++i )
                {
                    const u32 slot = readback.slots[ i ];
                    if( tiles.slot( readback.tiles[ i ] ) != slot || tiles.generation( slot ) != readback.generations[ i ] )
                    {
                        continue;   // 手放したか、貸し直した
                    }
                    shader::shallow_water_tile_status read{};
                    std::memcpy( &read, data + u64( slot ) * sizeof( read ), sizeof( read ) );
                    tiles.status( slot ) = { .wet = read.wet != 0, .change = read.change, .face_depth = read.face_depth, .max_depth = read.max_depth, .drain = read.drain };
                    drain += read.drain;
                    if( tiles.wakes( slot ) == readback.wakes[ i ] )
                    {
                        settled.push_back( readback.tiles[ i ] );
                    }
                }
                outflow += drain * readback.seconds;
                tiles.finish_step( readback.seconds, settings.sleep, settled );
                collect_shore_moves( readback, data );
            }
            outflow += tiles.sleeping_drain() * seconds;
        }

        // 作り直した水際の値の動きを足し、見た目に出るだけたまったタイルを知らせる
        void collect_shore_moves( const status_readback& readback, const std::byte* data )
        {
            for( std::size_t i = 0; data != nullptr && i < readback.shore_tiles.size(); ++i )
            {
                const u32 t = readback.shore_tiles[ i ];
                const u32 slot = readback.shore_slots[ i ];
                if( tiles.slot( t ) != slot || tiles.generation( slot ) != readback.shore_generations[ i ] )
                {
                    continue;   // 手放したか、貸し直した(手放したときに知らせてある)
                }
                shader::shallow_water_tile_status read{};
                std::memcpy( &read, data + u64( slot ) * sizeof( read ), sizeof( read ) );
                shore_moved.resize( tiles.tile_count(), 0.0f );
                shore_moved[ t ] += read.shore_moved;
                if( shore_moved[ t ] >= 1.0f )
                {
                    tell_shore_moved( t );
                }
            }
        }

        // 番号は全部の計算で通し(計算を作り直しても、読む側の古い cursor より後になる)
        void tell_shore_moved( u32 t )
        {
            static std::atomic<u64> serial = 0;
            shore_moved.resize( tiles.tile_count(), 0.0f );
            shore_serial.resize( tiles.tile_count(), 0 );
            shore_moves.resize( tiles.tile_count(), 0 );
            shore_last_serial = serial.fetch_add( 1, std::memory_order_relaxed ) + 1;
            shore_moved[ t ] = 0.0f;
            shore_serial[ t ] = shore_last_serial;
            ++shore_moves[ t ];
        }

        // 読み戻した滝の面をまとめる(GPU がそのフレームを終えた後)
        void collect_falls()
        {
            if( !fall_pending || device.frame_number() < fall_frame + rhi::frames_in_flight )
            {
                return;
            }
            fall_pending = false;
            const std::byte* data = device.mapped_data( fall_readback.get() );
            if( data == nullptr )
            {
                return;
            }
            u32 count = 0;
            std::memcpy( &count, data, 4 );
            count = std::min( count, fall_capacity );
            std::vector<water_fall_face> faces( count );
            for( u32 i = 0; i < count; ++i )
            {
                shader::shallow_water_fall read{};
                std::memcpy( &read, data + 16 + u64( i ) * sizeof( read ), sizeof( read ) );
                faces[ i ] = { .x = read.sample & 0xFFFFu, .z = read.sample >> 16, .direction = read.direction, .top = read.top, .drop = read.drop, .flow = read.flow };
            }
            falls = merge_fall_faces( faces, origin, spacing );
            ++falls_version;
        }

        // ---- このフレームの段取り ----

        // 1 フレームに進めるステップの上限(先回しの間は warm_up_steps)
        u32 max_steps() const noexcept { return warm_up > 0.0f ? warm_up_steps : max_steps_per_frame; }

        // 持つタイルの周りの数: 読み戻しが遅れる間(frames_in_flight + 1 フレームのステップ)に、水の先端が進める距離(1 ステップに courant サンプル)より広く
        u32 ring_radius() const noexcept
        {
            const float reach = settings.courant * float( max_steps() * ( rhi::frames_in_flight + 1 ) );
            return std::max( 1u, static_cast<u32>( std::ceil( reach / float( water_tiles::tile ) ) ) );
        }

        // 海岸のタイル(海のサンプルから、描く側が水を探す範囲 drawn.shore_radius サンプル以内にサンプルのあるタイル)を、水が無くても持つ。
        // 描く側は持つタイルでだけ水際までの距離を読める(持たないタイルは隣の海のサンプルしか調べず、水辺の帯の縁が格子の階段になる)。
        // 水は動かないのですぐ眠る
        void hold_coast()
        {
            std::vector<u32> coast;
            if( !fixed_bits.empty() )
            {
                const u32 samples_x = tiles.samples_x();
                const u32 samples_z = tiles.samples_z();
                const u32 reach = drawn.shore_radius;
                std::vector<u8> near_sea( tiles.tile_count(), 0 );
                for( u32 z = 0; z < samples_z; ++z )
                {
                    for( u32 x = 0; x < samples_x; ++x )
                    {
                        const std::size_t i = std::size_t( z ) * samples_x + x;
                        if( ( ( fixed_bits[ i / 32 ] >> ( i % 32 ) ) & 1u ) == 0 )
                        {
                            continue;
                        }
                        // 範囲の四角の角のタイル(範囲はタイルより小さいので、角で四角にかかるタイルが尽きる)
                        const u32 x0 = x > reach ? x - reach : 0;
                        const u32 z0 = z > reach ? z - reach : 0;
                        const u32 x1 = std::min( x + reach, samples_x - 1 );
                        const u32 z1 = std::min( z + reach, samples_z - 1 );
                        near_sea[ tiles.tile_of( x0, z0 ) ] = 1;
                        near_sea[ tiles.tile_of( x1, z0 ) ] = 1;
                        near_sea[ tiles.tile_of( x0, z1 ) ] = 1;
                        near_sea[ tiles.tile_of( x1, z1 ) ] = 1;
                    }
                }
                for( u32 t = 0; t < near_sea.size(); ++t )
                {
                    if( near_sea[ t ] )
                    {
                        coast.push_back( t );   // 全部が海のタイルは set_excluded() で外れる
                    }
                }
            }
            tiles.set_shore_tiles( std::move( coast ) );
        }

        // タイルを持つ・手放す(新しく持った枠と初めの水の枠は水の無い状態にする)。起きているタイルと表を作る
        bool update_tiles()
        {
            fresh_data.clear();
            fresh_data.assign( fill_slots.begin(), fill_slots.end() );
            for( const u32 t : tiles.keep_ring( ring_radius() ) )
            {
                fresh_data.push_back( tiles.slot( t ) );
                snapshots.mark_dirty( t );
                mark_shore( t );
            }
            // 描く側はタイルの表を読む(手放したタイルは水が無い)。スナップショットでも水を無くす
            for( const u32 t : tiles.take_released() )
            {
                snapshots.mark_released( t );
                tell_shore_moved( t );
            }
            tiles.collect_awake();
            awake_data.assign( tiles.awake().begin(), tiles.awake().end() );
            statistics.tiles = static_cast<u32>( tiles.live().size() );
            statistics.awake = static_cast<u32>( awake_data.size() );
            if( !reserve_slots( tiles.slot_capacity() ) )
            {
                return false;
            }
            statistics.slots = capacity;
            table_data.resize( tiles.tile_count() );
            for( u32 t = 0; t < tiles.tile_count(); ++t )
            {
                const u32 slot = tiles.slot( t );
                table_data[ t ] = slot == water_tiles::no_slot ? shader::shallow_water_no_slot
                                                               : slot | ( tiles.asleep( slot ) ? shader::shallow_water_asleep : 0u );
            }
            return true;
        }

        // 1 ステップの時間(起きているタイルの水深と面の水深に dt_margin を掛けて)と、このフレームのステップの数。
        // 時間をためて、1 ステップ分たまったら進める。先回しの間はフレームの時間の代わりに max_steps() ステップ分
        step_plan plan_steps( float seconds )
        {
            float deepest = 0.01f;
            for( const u32 t : awake_data )
            {
                const water_tile_status& status = tiles.status( tiles.slot( t ) );
                deepest = std::max( { deepest, status.face_depth, status.max_depth } );
            }
            const float limit_dt = std::min( settings.courant * spacing / std::sqrt( settings.gravity * deepest * dt_margin ), settings.max_step );
            const u32 limit = max_steps();
            const bool awake = !awake_data.empty();
            const bool warming = warm_up > 0.0f;
            if( warming )
            {
                const float advance = std::min( warm_up, limit_dt * static_cast<float>( limit ) );
                warm_up = warm_up - advance > 1e-3f ? warm_up - advance : 0.0f;
                pending_time = awake ? advance : 0.0f;
            }
            else
            {
                pending_time = awake ? pending_time + std::max( seconds, 0.0f ) : 0.0f;
            }
            step_plan plan;
            if( awake && pending_time >= limit_dt * ( 1.0f - 1e-4f ) )
            {
                plan = { static_cast<u32>( pending_time / limit_dt + 1e-4f ), limit_dt };
                if( plan.steps > limit )
                {
                    ++statistics.behind;
                    statistics.lost_time += double( pending_time ) - double( limit_dt ) * limit;
                    plan.steps = limit;
                    pending_time = 0.0f;   // 追いつけない分は捨てる
                }
                else
                {
                    pending_time = std::max( pending_time - limit_dt * static_cast<float>( plan.steps ), 0.0f );
                }
            }
            else if( warming && awake )
            {
                plan = { 1, std::max( pending_time, 1e-3f ) };   // 先回しの残りが 1 ステップより短い
                pending_time = 0.0f;
            }
            statistics.steps = plan.steps;
            statistics.dt = plan.dt;
            return plan;
        }

        // タイル t とその隣の、描く側のための値を作り直す(探す範囲は隣のタイルへ届く)
        void mark_shore( u32 t )
        {
            shore_dirty.resize( tiles.tile_count(), 0 );
            const i32 tx = static_cast<i32>( t % tiles.tiles_x() );
            const i32 tz = static_cast<i32>( t / tiles.tiles_x() );
            for( i32 z = std::max( tz - 1, 0 ); z <= std::min( tz + 1, static_cast<i32>( tiles.tiles_z() ) - 1 ); ++z )
            {
                for( i32 x = std::max( tx - 1, 0 ); x <= std::min( tx + 1, static_cast<i32>( tiles.tiles_x() ) - 1 ); ++x )
                {
                    shore_dirty[ static_cast<u32>( z ) * tiles.tiles_x() + static_cast<u32>( x ) ] = 1;
                }
            }
        }

        // 描く側のための値を作り直すタイルを shore_data に並べる(間隔ごと。先回しの間は全部のタイルが動くので、間隔を warm_up_shore_scale 倍に)
        bool plan_shore( bool has_heights )
        {
            shore_data.clear();
            statistics.shore_tiles = 0;
            const u64 now = device.frame_number();
            const u64 interval = u64( drawn.interval ) * ( warm_up > 0.0f ? warm_up_shore_scale : 1u );
            if( !has_heights || ( shore_made && now < shore_frame + interval ) )
            {
                return false;
            }
            shore_dirty.resize( tiles.tile_count(), 0 );
            for( const u32 t : tiles.live() )
            {
                if( shore_all || shore_dirty[ t ] != 0 )
                {
                    shore_data.push_back( t );
                }
            }
            std::fill( shore_dirty.begin(), shore_dirty.end(), u8( 0 ) );
            shore_all = false;
            if( shore_data.empty() )
            {
                return false;
            }
            shore_made = true;
            shore_frame = now;
            statistics.shore_tiles = static_cast<u32>( shore_data.size() );
            return true;
        }

        // 滝の面を探し直すか(間隔ごと。前の分を読み戻してから)
        bool plan_falls( bool has_heights )
        {
            live_data.clear();
            const u64 now = device.frame_number();
            if( fall_settings.interval == 0 || fall_settings.capacity == 0 || !has_heights || fall_pending || tiles.live().empty() ||
                ( falls_found && now < fall_frame + fall_settings.interval ) || !reserve_falls() )
            {
                return false;
            }
            live_data.assign( tiles.live().begin(), tiles.live().end() );
            return true;
        }

        // ---- パス ----

        frame_buffers import( render_graph& graph, rg_buffer heights, bool find_falls ) const
        {
            frame_buffers w;
            for( u32 b = 0; b < slot_buffer_count; ++b )
            {
                w.slots[ b ] = graph.import_buffer( slot_buffer_names[ b ], buffers[ b ].get() );
                w.previous[ b ] = previous[ b ] ? graph.import_buffer( "ne.shallow_water.previous", previous[ b ].get() ) : rg_buffer{};
            }
            w.table = graph.import_buffer( "ne.shallow_water.tiles", table.buffer.get() );
            w.awake = graph.import_buffer( "ne.shallow_water.awake", awake_list.buffer.get() );
            w.fresh = graph.import_buffer( "ne.shallow_water.fresh", fresh_list.buffer.get() );
            w.live = graph.import_buffer( "ne.shallow_water.live", live_list.buffer.get() );
            w.shore = shore_data.empty() ? rg_buffer{} : graph.import_buffer( "ne.shallow_water.shore_list", shore_list.buffer.get() );
            w.sources = graph.import_buffer( "ne.shallow_water.sources", sources.get() );
            w.source_ranges = graph.import_buffer( "ne.shallow_water.source_ranges", source_ranges.get() );
            w.fixed = graph.import_buffer( "ne.shallow_water.fixed", fixed.get() );
            w.edges = graph.import_buffer( "ne.shallow_water.edges", edges.get() );
            if( find_falls )
            {
                w.fall_list = graph.import_buffer( "ne.shallow_water.falls", fall_list.get() );
                w.fall_count = graph.import_buffer( "ne.shallow_water.fall_count", fall_count.get() );
            }
            w.heights = heights;
            return w;
        }

        // 表・並びを送り、大きくした枠のバッファへ前の中身をコピーする(毎フレームの小さなもの。フレームの一時領域から)
        void add_upload( render_graph& graph, const frame_buffers& w, bool send_table )
        {
            if( send_table )
            {
                sent_table = table_data;
            }
            struct upload_data
            {
                frame_buffers w;
            };
            graph.add_pass<upload_data>(
                "shallow_water.upload", render::queue_type::graphics,
                [ & ]( rg_builder& builder, upload_data& d ) {
                    d.w = w;
                    for( const rg_buffer b : { w.table, w.awake, w.fresh, w.live } )
                    {
                        builder.write( b, rg_access::copy_dest );
                    }
                    if( w.shore )
                    {
                        builder.write( w.shore, rg_access::copy_dest );
                    }
                    if( w.fall_count )
                    {
                        builder.write( w.fall_count, rg_access::copy_dest );
                    }
                    for( u32 b = 0; w.previous[ 0 ] && b < slot_buffer_count; ++b )
                    {
                        builder.write( w.slots[ b ], rg_access::copy_dest );
                        builder.read( w.previous[ b ], rg_access::copy_source );
                    }
                    builder.side_effect();
                },
                [ self = this, send_table ]( const upload_data& d, rg_context& context ) {
                    rhi::command_context& commands = context.commands();
                    const auto send = [ & ]( rg_buffer target, std::span<const std::byte> bytes ) {
                        if( !bytes.empty() )
                        {
                            commands.update_buffer( context.buffer( target ), 0, bytes );
                        }
                    };
                    if( send_table )
                    {
                        send( d.w.table, bytes_of( self->table_data ) );
                    }
                    send( d.w.awake, bytes_of( self->awake_data ) );
                    send( d.w.fresh, bytes_of( self->fresh_data ) );
                    send( d.w.live, bytes_of( self->live_data ) );
                    if( d.w.shore )
                    {
                        send( d.w.shore, bytes_of( self->shore_data ) );
                    }
                    if( d.w.fall_count )
                    {
                        const std::array<u32, 4> zero = {};
                        send( d.w.fall_count, std::as_bytes( std::span( zero ) ) );
                    }
                    if( d.w.previous[ 0 ] )
                    {
                        for( u32 b = 0; b < slot_buffer_count; ++b )
                        {
                            commands.copy_buffer( context.buffer( d.w.slots[ b ] ), 0, context.buffer( d.w.previous[ b ] ), 0,
                                                  slot_bytes( b ) * self->previous_capacity );
                        }
                        self->previous_capacity = 0;   // コピーした(バッファは次のフレームで手放す)
                    }
                } );
        }

        // 初めの水深を枠へコピーする(reset の後)。水深は初期データ付きのバッファで送ってある
        void add_fill( render_graph& graph, const frame_buffers& w )
        {
            if( fill_slots.empty() )
            {
                return;
            }
            fill_source = create( u64( fill_depths.size() ) * 4u, rhi::buffer_usage::shader_resource, "ne.shallow_water.fill", rhi::memory_type::gpu,
                                  bytes_of( fill_depths ) );
            if( fill_source )
            {
                struct fill_data
                {
                    rg_buffer source;
                    rg_buffer depth;
                };
                const rg_buffer source = graph.import_buffer( "ne.shallow_water.fill", fill_source.get() );
                graph.add_pass<fill_data>(
                    "shallow_water.fill", render::queue_type::graphics,
                    [ & ]( rg_builder& builder, fill_data& d ) {
                        d.source = builder.read( source, rg_access::copy_source );
                        d.depth = builder.write( w.slots[ depth_buffer ], rg_access::copy_dest );
                        builder.side_effect();
                    },
                    [ slot_indices = std::move( fill_slots ) ]( const fill_data& d, rg_context& context ) {
                        constexpr u64 bytes = u64( cells ) * 4u;
                        for( std::size_t i = 0; i < slot_indices.size(); ++i )
                        {
                            context.commands().copy_buffer( context.buffer( d.depth ), u64( slot_indices[ i ] ) * bytes, context.buffer( d.source ), i * bytes, bytes );
                        }
                    } );
            }
            fill_slots.clear();
            fill_depths.clear();
        }

        shader::shallow_water_constants constants( float dt ) const
        {
            return { .tiles = 0,
                     .list = 0,
                     .count = 0,
                     .heights = shader::invalid_index,
                     .fixed = shader::invalid_index,
                     .sources = shader::invalid_index,
                     .source_ranges = 0,
                     .samples_x = tiles.samples_x(),
                     .samples_z = tiles.samples_z(),
                     .tiles_x = tiles.tiles_x(),
                     .open_edges = settings.open_edges ? 1u : 0u,
                     .spacing = spacing,
                     .dt = dt,
                     .gravity = settings.gravity,
                     .manning = settings.manning,
                     .theta = std::clamp( settings.theta, 0.0f, 1.0f ),
                     .max_froude = settings.max_froude,
                     .wet_depth = settings.wet_depth,
                     .fixed_level = fixed_level,
                     .fall_min_drop = fall_settings.min_drop,
                     .fall_min_flow = fall_settings.min_flow,
                     .fall_capacity = fall_capacity,
                     .source_scale = source_scale,
                     .edges = shader::invalid_index,
                     .edge_distance = edge_distance,
                     .thin_flow = std::max( drawn.thin_flow, 0.0f ),
                     .film_depth = std::max( drawn.film_depth, 0.0f ),
                     .shore_radius = drawn.shore_radius };
        }

        // パスを 1 つ足す(list はタイルの番号か、水の無い状態にする枠の番号。1 グループ = list の 1 つ)
        void add_stage( render_graph& graph, const frame_buffers& w, std::string_view name, rhi::pipeline_handle pipeline, rg_buffer list, u32 count,
                        const shader::shallow_water_constants& base, stage_kind kind = stage_kind::step ) const
        {
            struct stage_data
            {
                frame_buffers w;
                rg_buffer list;
            };
            graph.add_pass<stage_data>(
                name, render::queue_type::graphics,
                [ & ]( rg_builder& builder, stage_data& d ) {
                    d.w = w;
                    d.list = builder.read( list );
                    for( const rg_buffer b : { w.table, w.sources, w.source_ranges, w.fixed, w.edges } )
                    {
                        builder.read( b );
                    }
                    if( w.heights )
                    {
                        builder.read( w.heights );
                    }
                    for( const rg_buffer b : w.slots )
                    {
                        builder.write( b );
                    }
                    if( kind == stage_kind::falls )
                    {
                        builder.write( w.fall_list );
                        builder.write( w.fall_count );
                    }
                    builder.side_effect();
                },
                [ pipeline, base, count, kind, has_sources = !source_data.empty(), has_fixed = !fixed_bits.empty(),
                  has_edges = !edge_data.empty() ]( const stage_data& d,
                                                                                                                       rg_context& context ) {
                    shader::shallow_water_constants c = base;
                    c.tiles = context.bindless( d.w.table );
                    c.list = context.bindless( d.list );
                    c.count = count;
                    c.heights = d.w.heights ? context.bindless( d.w.heights ) : shader::invalid_index;
                    c.sources = has_sources ? context.bindless( d.w.sources ) : shader::invalid_index;
                    c.source_ranges = context.bindless( d.w.source_ranges );
                    c.fixed = has_fixed ? context.bindless( d.w.fixed ) : shader::invalid_index;
                    c.edges = has_edges ? context.bindless( d.w.edges ) : shader::invalid_index;
                    std::array<rhi::unordered_access_view, slot_buffer_count + 2> uavs;
                    for( u32 b = 0; b < slot_buffer_count; ++b )
                    {
                        uavs[ b ] = context.uav( d.w.slots[ b ] );
                    }
                    u32 used = slot_buffer_count;
                    if( kind == stage_kind::falls )
                    {
                        uavs[ used++ ] = context.uav( d.w.fall_list );    // u11
                        uavs[ used++ ] = context.uav( d.w.fall_count );   // u12
                    }
                    rhi::command_context& commands = context.commands();
                    commands.set_pipeline( pipeline );
                    commands.set_constant_buffer( c );
                    commands.set_unordered_access( std::span( uavs ).first( used ) );
                    dispatch_list( commands, count );
                } );
        }

        // 起きていたタイルと、描く側のための値を作り直したタイルの状態を読み戻す(枠の順のまま全部。そのタイルの枠だけを使う)
        void add_status_readback( render_graph& graph, const frame_buffers& w, const step_plan& plan )
        {
            status_readback& readback = readbacks[ device.frame_number() % rhi::frames_in_flight ];
            const u64 bytes = u64( capacity ) * sizeof( shader::shallow_water_tile_status );
            if( readback.capacity < bytes )
            {
                readback.buffer = create( bytes, rhi::buffer_usage::none, "ne.shallow_water.readback", rhi::memory_type::readback );
                readback.capacity = readback.buffer ? bytes : 0;
            }
            if( !readback.buffer )
            {
                return;
            }
            readback.pending = true;
            readback.seconds = plan.dt * static_cast<float>( plan.steps );
            readback.tiles.clear();
            readback.slots.clear();
            readback.generations.clear();
            readback.wakes.clear();
            if( plan.steps > 0 )
            {
                readback.tiles = awake_data;
            }
            for( const u32 t : readback.tiles )
            {
                const u32 slot = tiles.slot( t );
                readback.slots.push_back( slot );
                readback.generations.push_back( tiles.generation( slot ) );
                readback.wakes.push_back( tiles.wakes( slot ) );
            }
            readback.shore_tiles = shore_data;
            readback.shore_slots.clear();
            readback.shore_generations.clear();
            for( const u32 t : shore_data )
            {
                readback.shore_slots.push_back( tiles.slot( t ) );
                readback.shore_generations.push_back( tiles.generation( tiles.slot( t ) ) );
            }
            add_copy( graph, w.slots[ status_buffer ], readback.buffer.get(), 0, bytes, "shallow_water.readback" );
        }

        // 滝の面を並べて読み戻す
        void add_falls( render_graph& graph, const frame_buffers& w, rhi::pipeline_handle pipeline, const shader::shallow_water_constants& base )
        {
            add_stage( graph, w, "shallow_water.falls", pipeline, w.live, static_cast<u32>( live_data.size() ), base, stage_kind::falls );
            fall_pending = true;
            falls_found = true;
            fall_frame = device.frame_number();
            struct fall_read_data
            {
                rg_buffer count;
                rg_buffer list;
            };
            graph.add_pass<fall_read_data>(
                "shallow_water.falls.readback", render::queue_type::graphics,
                [ & ]( rg_builder& builder, fall_read_data& d ) {
                    d.count = builder.read( w.fall_count, rg_access::copy_source );
                    d.list = builder.read( w.fall_list, rg_access::copy_source );
                    builder.side_effect();   // 書き先はグラフの外
                },
                [ target = fall_readback.get(), bytes = u64( fall_capacity ) * sizeof( shader::shallow_water_fall ) ]( const fall_read_data& d,
                                                                                                                       rg_context& context ) {
                    context.commands().copy_buffer( target, 0, context.buffer( d.count ), 0, 16 );   // 数
                    context.commands().copy_buffer( target, 16, context.buffer( d.list ), 0, bytes );
                } );
        }

        // 水深を読み戻す(デバッグ)
        void add_capture( render_graph& graph, const frame_buffers& w )
        {
            capture_requested = false;
            const u64 bytes = u64( capacity ) * cells * 4u;
            capture_buffer = create( bytes, rhi::buffer_usage::none, "ne.shallow_water.capture", rhi::memory_type::readback );
            if( !capture_buffer )
            {
                return;
            }
            capture_pending = true;
            capture_frame = device.frame_number();
            capture_slots.assign( tiles.slots().begin(), tiles.slots().end() );
            add_copy( graph, w.slots[ depth_buffer ], capture_buffer.get(), 0, bytes, "shallow_water.capture" );
        }

        // グラフの外のバッファ(読み戻し)へコピーするパス
        static void add_copy( render_graph& graph, rg_buffer source, rhi::buffer_handle target, u64 offset, u64 bytes, std::string_view name )
        {
            struct copy_data
            {
                rg_buffer source;
            };
            graph.add_pass<copy_data>(
                name, render::queue_type::graphics,
                [ & ]( rg_builder& builder, copy_data& d ) {
                    d.source = builder.read( source, rg_access::copy_source );
                    builder.side_effect();   // 書き先はグラフの外
                },
                [ target, offset, bytes ]( const copy_data& d, rg_context& context ) {
                    context.commands().copy_buffer( target, offset, context.buffer( d.source ), 0, bytes );
                } );
        }
    };

    gpu_shallow_water::gpu_shallow_water( rhi::device& device, u32 sample_count_x, u32 sample_count_z, float spacing, const shallow_water_settings& water_settings )
        : m_impl( std::make_unique<impl>( device, sample_count_x, sample_count_z, spacing, water_settings ) )
    {
    }

    gpu_shallow_water::~gpu_shallow_water() = default;

    const shallow_water_settings& gpu_shallow_water::settings() const noexcept { return m_impl->settings; }
    u32 gpu_shallow_water::samples_x() const noexcept { return m_impl->tiles.samples_x(); }
    u32 gpu_shallow_water::samples_z() const noexcept { return m_impl->tiles.samples_z(); }
    const water_tiles& gpu_shallow_water::tiles() const noexcept { return m_impl->tiles; }
    void gpu_shallow_water::set_origin( glm::vec2 origin ) noexcept { m_impl->origin = origin; }
    float gpu_shallow_water::warm_up_remaining() const noexcept { return m_impl->warm_up; }
    float gpu_shallow_water::source_scale() const noexcept { return m_impl->source_scale; }
    void gpu_shallow_water::wake( sample_rect rect ) { m_impl->tiles.wake( rect ); }
    water_fall_settings& gpu_shallow_water::fall_settings() noexcept { return m_impl->fall_settings; }
    const std::vector<waterfall>& gpu_shallow_water::falls() const noexcept { return m_impl->falls; }
    u64 gpu_shallow_water::falls_version() const noexcept { return m_impl->falls_version; }
    std::shared_ptr<const water_snapshot> gpu_shallow_water::snapshot() const noexcept { return m_impl->snapshots.snapshot(); }
    water_snapshot_settings& gpu_shallow_water::snapshot_settings() noexcept { return m_impl->snapshots.settings(); }
    double gpu_shallow_water::outflow() const noexcept { return m_impl->outflow; }
    const gpu_shallow_water_statistics& gpu_shallow_water::statistics() const noexcept { return m_impl->statistics; }

    std::vector<water_tile_report> gpu_shallow_water::report() const
    {
        std::vector<water_tile_report> out = m_impl->tiles.report();
        for( water_tile_report& r : out )
        {
            r.shore_moves = r.tile < m_impl->shore_moves.size() ? m_impl->shore_moves[ r.tile ] : 0u;
        }
        return out;
    }

    void gpu_shallow_water::shore_moved_since( u64& cursor, std::vector<u32>& out ) const
    {
        const impl& self = *m_impl;
        if( self.shore_last_serial <= cursor )
        {
            return;
        }
        for( u32 t = 0; t < self.shore_serial.size(); ++t )
        {
            if( self.shore_serial[ t ] > cursor )
            {
                out.push_back( t );
            }
        }
        cursor = self.shore_last_serial;
    }
    u32 gpu_shallow_water::ring_radius() const noexcept { return m_impl->ring_radius(); }
    void gpu_shallow_water::request_capture() noexcept { m_impl->capture_requested = true; }

    void gpu_shallow_water::set_sources( std::span<const water_source> sources )
    {
        impl& self = *m_impl;
        struct placed
        {
            u32 tile;
            shader::shallow_water_source source;
        };
        std::vector<placed> list;
        std::vector<u32> source_tiles;
        for( const water_source& s : sources )
        {
            if( s.x >= samples_x() || s.z >= samples_z() || s.flow <= 0.0f )
            {
                continue;
            }
            const u32 t = self.tiles.tile_of( s.x, s.z );
            list.push_back( { t, { ( s.z % water_tiles::tile ) * water_tiles::tile + s.x % water_tiles::tile, s.flow } } );
            source_tiles.push_back( t );
        }
        std::ranges::stable_sort( list, {}, &placed::tile );
        self.source_data.clear();
        std::ranges::fill( self.source_range_data, 0u );
        for( const placed& p : list )
        {
            if( self.source_range_data[ p.tile * 2 + 1 ] == 0 )
            {
                self.source_range_data[ p.tile * 2 ] = static_cast<u32>( self.source_data.size() );
            }
            ++self.source_range_data[ p.tile * 2 + 1 ];
            self.source_data.push_back( p.source );
        }
        self.sources_dirty = true;
        self.tiles.set_source_tiles( std::move( source_tiles ) );
    }

    void gpu_shallow_water::set_source_scale( float scale )
    {
        scale = std::max( scale, 0.0f );
        if( scale != m_impl->source_scale )
        {
            m_impl->source_scale = scale;
            m_impl->tiles.wake_all();
        }
    }

    void gpu_shallow_water::warm_up( float seconds, u32 steps_per_frame )
    {
        m_impl->warm_up = std::max( seconds, 0.0f );
        m_impl->warm_up_steps = std::max( steps_per_frame, 1u );
        m_impl->tiles.wake_all();
    }

    void gpu_shallow_water::set_fixed( std::vector<u8> mask, float level )
    {
        impl& self = *m_impl;
        const std::size_t count = std::size_t( samples_x() ) * samples_z();
        NE_ASSERT( mask.empty() || mask.size() == count );
        self.fixed_bits.clear();
        std::vector<u8> excluded;
        if( mask.size() == count )
        {
            self.fixed_bits.assign( ( count + 31 ) / 32, 0u );
            excluded.assign( self.tiles.tile_count(), 1 );
            for( u32 z = 0; z < samples_z(); ++z )
            {
                for( u32 x = 0; x < samples_x(); ++x )
                {
                    const std::size_t i = std::size_t( z ) * samples_x() + x;
                    if( mask[ i ] != 0 )
                    {
                        self.fixed_bits[ i / 32 ] |= 1u << ( i % 32 );
                    }
                    else
                    {
                        excluded[ self.tiles.tile_of( x, z ) ] = 0;
                    }
                }
            }
        }
        self.fixed_level = level;
        self.fixed_dirty = true;
        self.shore_all = true;
        self.snapshots.set_fixed( self.fixed_bits.empty() ? nullptr : std::make_shared<const std::vector<u32>>( self.fixed_bits ), level );
        self.tiles.set_excluded( std::move( excluded ) );
        self.hold_coast();
    }

    void gpu_shallow_water::set_edges( std::span<const water_edge> edges, float distance )
    {
        impl& self = *m_impl;
        const std::size_t count = 2 * ( std::size_t( samples_x() ) + samples_z() );
        NE_ASSERT( edges.empty() || edges.size() == count );
        self.edge_data.clear();
        if( edges.size() == count )
        {
            self.edge_data.reserve( count );
            for( const water_edge& e : edges )
            {
                self.edge_data.push_back( { .level = e.level, .standing = e.standing ? 1u : 0u } );
            }
        }
        self.edge_distance = distance;
        self.edges_dirty = true;
        self.tiles.wake_all();
    }

    void gpu_shallow_water::fill_from( std::span<const float> ground, std::span<const float> water )
    {
        const std::size_t count = std::size_t( samples_x() ) * samples_z();
        NE_ASSERT( ground.size() == count && ( water.empty() || water.size() == count ) );
        impl& self = *m_impl;
        self.tiles.clear();
        self.fill_slots.clear();
        self.fill_depths.clear();
        self.outflow = 0.0;
        self.shore_all = true;
        self.snapshots.reset();
        const auto fixed = [ & ]( std::size_t i ) { return !self.fixed_bits.empty() && ( ( self.fixed_bits[ i / 32 ] >> ( i % 32 ) ) & 1u ) != 0; };
        std::vector<u32> filled( self.tiles.tile_count(), water_tiles::no_slot );   // タイル → fill の番号
        for( u32 z = 0; ground.size() == count && water.size() == count && z < samples_z(); ++z )
        {
            for( u32 x = 0; x < samples_x(); ++x )
            {
                const std::size_t i = std::size_t( z ) * samples_x() + x;
                const float d = water[ i ] - ground[ i ];
                if( d <= 0.0f || fixed( i ) )
                {
                    continue;
                }
                const u32 t = self.tiles.tile_of( x, z );
                const u32 slot = self.tiles.take( t );
                if( filled[ t ] == water_tiles::no_slot )
                {
                    filled[ t ] = static_cast<u32>( self.fill_slots.size() );
                    self.fill_slots.push_back( slot );
                    self.snapshots.mark_dirty( t );
                    self.fill_depths.resize( self.fill_depths.size() + cells, 0.0f );
                }
                self.fill_depths[ std::size_t( filled[ t ] ) * cells + ( z % water_tiles::tile ) * water_tiles::tile + x % water_tiles::tile ] = d;
                water_tile_status& status = self.tiles.status( slot );
                status.wet = true;
                status.max_depth = std::max( status.max_depth, d );
            }
        }
        for( status_readback& r : self.readbacks )
        {
            r.pending = false;   // 前のフレームの読み戻しは捨てる(枠を貸し直した)
        }
    }

    void gpu_shallow_water::set_drawn_water( const drawn_water_settings& drawn )
    {
        if( drawn != m_impl->drawn )
        {
            const bool reach_changed = drawn.shore_radius != m_impl->drawn.shore_radius;
            m_impl->drawn = drawn;
            m_impl->shore_all = true;
            if( reach_changed )
            {
                m_impl->hold_coast();
            }
        }
    }

    const drawn_water_settings& gpu_shallow_water::drawn_water() const noexcept { return m_impl->drawn; }

    bool gpu_shallow_water::begin_frame( u64 frame ) noexcept
    {
        const bool fresh = !m_impl->has_frame || m_impl->frame != frame;
        m_impl->has_frame = true;
        m_impl->frame = frame;
        return fresh;
    }

    u32 gpu_shallow_water::add_passes( render_graph& graph, rg_buffer heights, float seconds, const shallow_water_pipelines& pipelines )
    {
        impl& self = *m_impl;
        self.fill_source = {};   // 前のフレームの初めの水深(GPU が使い終わってから解放される)
        self.collect_status( seconds );
        self.collect_falls();
        if( !self.update_tiles() )
        {
            return 0;
        }
        const step_plan plan = self.plan_steps( seconds );
        if( plan.steps > 0 )
        {
            for( const u32 t : self.awake_data )
            {
                self.snapshots.mark_dirty( t );
            }
        }
        self.snapshots.collect( self.tiles );
        const bool take_snapshot = self.snapshots.plan( self.tiles );
        if( plan.steps > 0 )
        {
            for( const u32 t : self.awake_data )
            {
                self.mark_shore( t );
            }
        }
        const bool find_falls = self.plan_falls( static_cast<bool>( heights ) );
        const bool make_shore = self.plan_shore( static_cast<bool>( heights ) );
        const bool send_table = self.table_data != self.sent_table || !self.table.buffer;
        const bool idle = plan.steps == 0 && !find_falls && !make_shore && self.fresh_data.empty() && !send_table && self.fill_slots.empty() && !self.previous[ 0 ] &&
                          !self.capture_requested && !self.sources_dirty && !self.fixed_dirty && !self.edges_dirty &&
                          !take_snapshot;
        if( idle )
        {
            return 0;
        }

        const u64 table_bytes = u64( self.tiles.tile_count() ) * 4u;
        if( !self.reserve( self.table, table_bytes, "ne.shallow_water.tiles" ) ||
            !self.reserve( self.awake_list, u64( self.awake_data.size() ) * 4u, "ne.shallow_water.awake" ) ||
            !self.reserve( self.fresh_list, u64( self.fresh_data.size() ) * 4u, "ne.shallow_water.fresh" ) ||
            !self.reserve( self.live_list, u64( self.live_data.size() ) * 4u, "ne.shallow_water.live" ) ||
            !self.reserve( self.shore_list, u64( self.shore_data.size() ) * 4u, "ne.shallow_water.shore_list" ) ||
            !self.send_settings() )
        {
            return 0;
        }

        const frame_buffers w = self.import( graph, heights, find_falls );
        const shader::shallow_water_constants base = self.constants( plan.dt );
        const u32 awake = static_cast<u32>( self.awake_data.size() );
        self.add_upload( graph, w, send_table );
        if( !self.fresh_data.empty() )
        {
            self.add_stage( graph, w, "shallow_water.reset", pipelines.reset, w.fresh, static_cast<u32>( self.fresh_data.size() ), base );
        }
        self.add_fill( graph, w );
        for( u32 i = 0; i < plan.steps; ++i )
        {
            self.add_stage( graph, w, "shallow_water.copy", pipelines.copy, w.awake, awake, base );
            self.add_stage( graph, w, "shallow_water.faces", pipelines.faces, w.awake, awake, base );
            self.add_stage( graph, w, "shallow_water.limit", pipelines.limit, w.awake, awake, base );
            self.add_stage( graph, w, "shallow_water.apply", pipelines.apply, w.awake, awake, base );
            self.add_stage( graph, w, "shallow_water.depth", pipelines.depth, w.awake, awake, base );
        }
        if( find_falls )
        {
            self.add_falls( graph, w, pipelines.falls, base );
        }
        if( make_shore )
        {
            // 水面を全部のタイルで決めてから、近くの水を探す(隣のタイルの水面も読む)
            const u32 count = static_cast<u32>( self.shore_data.size() );
            self.add_stage( graph, w, "shallow_water.wet", pipelines.wet, w.shore, count, base );
            self.add_stage( graph, w, "shallow_water.shore", pipelines.shore, w.shore, count, base );
        }
        if( plan.steps > 0 || make_shore )
        {
            self.add_status_readback( graph, w, plan );
        }
        if( take_snapshot )
        {
            self.snapshots.add_pass( graph, w.slots[ depth_buffer ] );
        }
        if( self.capture_requested )
        {
            self.add_capture( graph, w );
        }
        return plan.steps;
    }

    water_flow_buffers gpu_shallow_water::import_flow( render_graph& graph ) const
    {
        const impl& self = *m_impl;
        if( !self.buffers[ 0 ] || !self.table.buffer )
        {
            return {};
        }
        return { .tiles = graph.import_buffer( "ne.shallow_water.tiles", self.table.buffer.get() ),
                 .depth = graph.import_buffer( slot_buffer_names[ depth_buffer ], self.buffers[ depth_buffer ].get() ),
                 .east = graph.import_buffer( slot_buffer_names[ east_buffer ], self.buffers[ east_buffer ].get() ),
                 .south = graph.import_buffer( slot_buffer_names[ south_buffer ], self.buffers[ south_buffer ].get() ),
                 .shore = graph.import_buffer( slot_buffer_names[ shore_buffer ], self.buffers[ shore_buffer ].get() ),
                 .fixed = self.fixed_bits.empty() || !self.fixed ? rg_buffer{} : graph.import_buffer( "ne.shallow_water.fixed", self.fixed.get() ),
                 .tiles_x = self.tiles.tiles_x(),
                 .fixed_level = self.fixed_level };
    }

    const water_node_mask& gpu_shallow_water::node_mask( const lod_tree& tree )
    {
        impl& self = *m_impl;
        water_node_mask& mask = self.mask;
        const u64 version = self.tiles.live_version() ^ ( u64( tree.level_count() ) << 48 );
        if( version == self.mask_version && mask.levels.size() == tree.level_count() )
        {
            return mask;
        }
        self.mask_version = version;
        mask.levels.assign( tree.level_count(), {} );
        mask.nodes_x.assign( tree.level_count(), 0 );
        for( u32 level = 0; level < tree.level_count(); ++level )
        {
            mask.nodes_x[ level ] = tree.nodes_x( level );
            mask.levels[ level ].assign( std::size_t( tree.nodes_x( level ) ) * tree.nodes_z( level ), 0 );
        }
        if( tree.level_count() == 0 )
        {
            return mask;
        }
        // LOD 0 のノード = タイル(端のタイルは最後のノードの縁のサンプル)。粗い LOD は子のフラグの OR
        for( const u32 t : self.tiles.live() )
        {
            const u32 x = std::min( t % self.tiles.tiles_x(), tree.nodes_x( 0 ) - 1 );
            const u32 z = std::min( t / self.tiles.tiles_x(), tree.nodes_z( 0 ) - 1 );
            mask.levels[ 0 ][ std::size_t( z ) * tree.nodes_x( 0 ) + x ] = 1;
        }
        for( u32 level = 1; level < tree.level_count(); ++level )
        {
            for( u32 z = 0; z < tree.nodes_z( level - 1 ); ++z )
            {
                for( u32 x = 0; x < tree.nodes_x( level - 1 ); ++x )
                {
                    if( mask.levels[ level - 1 ][ std::size_t( z ) * tree.nodes_x( level - 1 ) + x ] != 0 )
                    {
                        const u32 px = std::min( x / 2, tree.nodes_x( level ) - 1 );
                        const u32 pz = std::min( z / 2, tree.nodes_z( level ) - 1 );
                        mask.levels[ level ][ std::size_t( pz ) * tree.nodes_x( level ) + px ] = 1;
                    }
                }
            }
        }
        return mask;
    }

    std::optional<std::vector<float>> gpu_shallow_water::take_capture( bool gpu_idle )
    {
        impl& self = *m_impl;
        if( !self.capture_pending || ( !gpu_idle && self.device.frame_number() < self.capture_frame + rhi::frames_in_flight ) )
        {
            return std::nullopt;
        }
        const std::byte* data = self.device.mapped_data( self.capture_buffer.get() );
        if( data == nullptr )
        {
            return std::nullopt;
        }
        self.capture_pending = false;
        std::vector<float> depth( std::size_t( samples_x() ) * samples_z(), 0.0f );
        for( u32 z = 0; z < samples_z(); ++z )
        {
            for( u32 x = 0; x < samples_x(); ++x )
            {
                const u32 slot = self.capture_slots[ self.tiles.tile_of( x, z ) ];
                if( slot == water_tiles::no_slot )
                {
                    continue;
                }
                const u64 offset = ( u64( slot ) * cells + ( z % water_tiles::tile ) * water_tiles::tile + x % water_tiles::tile ) * 4u;
                std::memcpy( &depth[ std::size_t( z ) * samples_x() + x ], data + offset, 4 );
            }
        }
        self.capture_buffer = {};
        return depth;
    }
}
