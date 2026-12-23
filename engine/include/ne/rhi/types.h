#pragma once

// rhi の共通の型: ハンドル、リソースとパイプラインの定義、状態、形式。

#include "ne/core/handle.h"
#include "ne/core/types.h"

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>

namespace ne::rhi
{
    // GPU 上で同時に実行中にできるフレームの数(ゲーム N / 描画 N-1 / GPU N-2 の3段のうち GPU 側)
    inline constexpr u32 frames_in_flight = 2;

    enum class queue_type : u8
    {
        graphics,
        compute,
        copy,
    };
    inline constexpr u32 queue_type_count = 3;

    // ドライバーが動作中にシェーダーを最適化し直すこと(device::set_driver_optimization())
    enum class driver_optimization : u8
    {
        automatic,   // ドライバーに任せる(既定。CPU の負荷などで入ったり切れたりする)
        always,      // いつも続けさせる(GPU の時間を測るとき。CPU の負荷は増える)
    };
    enum class driver_optimization_state : u8
    {
        unsupported,   // 指定できない
        working,       // 最適化の途中(まだ描いて様子を見たい、または裏でコンパイルしている)
        finished,
    };

    enum class format : u16
    {
        unknown,
        r8g8b8a8_unorm,
        r8g8b8a8_unorm_srgb,
        b8g8r8a8_unorm,
        b8g8r8a8_unorm_srgb,
        r10g10b10a2_unorm,
        r16g16b16a16_float,
        r11g11b10_float,
        r8_unorm,
        r16_float,
        r16g16_float,
        r32_float,
        d32_float,
        bc5_unorm,        // ブロック圧縮(4×4 ピクセル 16 バイト)。シェーダーから読むだけ(初期データで作る)
        bc7_unorm,
        bc7_unorm_srgb,
        bc6h_ufloat,      // BC6H(HDR。符号なしの半精度の範囲。環境マップに使う)
    };

    enum class cull_mode : u8
    {
        none,
        front,
        back,
    };

    enum class primitive_topology : u8
    {
        triangle_list,
        triangle_strip,
        line_list,
        point_list,
    };

    using pipeline_handle = handle<struct pipeline_tag>;
    using buffer_handle = handle<struct buffer_tag>;
    using texture_handle = handle<struct texture_tag>;
    using command_signature_handle = handle<struct command_signature_tag>;
    using memory_handle = handle<struct memory_tag>;   // リソースを置くための GPU のメモリのハンドル(エイリアシング用)
    using acceleration_structure_handle = handle<struct acceleration_structure_tag>;   // レイトレーシングの加速構造(BLAS / TLAS)のハンドル

    // compute のディスパッチのグループ数(threads 個を group_size 個ずつ。端数は切り上げ)
    constexpr u32 group_count( u32 threads, u32 group_size ) noexcept
    {
        return ( threads + group_size - 1 ) / group_size;
    }

    // GPU の時間の計測(command_context::begin_timer() / end_timer())。1 フレームに max_gpu_timers 個まで
    inline constexpr u32 max_gpu_timers = 256;

    // device::upload_constants() でこのフレームの一時領域にコピーした定数。このフレームの間、どちらのキューのリストでも
    // command_context::set_view_constants() で置ける(1 回コピーして、graphics と compute の両方に置く)
    struct frame_constants
    {
        u64 address = 0;   // 定数を置いた GPU のアドレス(0 なら無し)
        u32 size = 0;      // 定数の大きさ(バイト)
        explicit operator bool() const noexcept { return address != 0; }
    };

    struct gpu_timer
    {
        static constexpr u32 invalid = 0xFFFFFFFFu;
        u32 index = invalid;   // device::timer_results() の milliseconds の添字
        explicit operator bool() const noexcept { return index != invalid; }
    };

    // あるフレームのタイマーの結果
    struct gpu_timer_results
    {
        u64 frame_number = 0;                 // 計測したフレームの番号(device::frame_number())
        std::span<const float> milliseconds;  // gpu_timer::index ごとの時間。結果が無ければ空
        // gpu_timer::index ごとの開始の時刻(ミリ秒。そのフレームの最初のタイマーの開始が 0)。graphics と compute のキューの時計は
        // GetClockCalibration で CPU の時計に合わせてあるので、キューをまたいで比べられる(milliseconds と同じ数)
        std::span<const float> begin_ms;
    };

    // GPU メモリの区分。D3D12 の Resource Heap Tier 1 では、1 つのヒープに置けるのはこのうち1種類だけ
    enum class memory_category : u8
    {
        buffers,
        textures,         // テクスチャ(レンダーターゲットと深度を除く)
        render_targets,   // レンダーターゲットと深度のテクスチャ
    };
    inline constexpr u32 memory_category_count = 3;

    struct memory_requirements
    {
        u64 size = 0;
        u64 alignment = 0;
        memory_category category = memory_category::buffers;
    };

    // バインドレスのディスクリプタ番号(シェーダーで g_buffers[ index ] のように使う)が無いことを表す値
    inline constexpr u32 invalid_bindless_index = 0xFFFFFFFFu;

    // ビット演算できる列挙型
    template <class E>
    struct enable_flags : std::false_type
    {
    };

    template <class E>
        requires enable_flags<E>::value
    constexpr E operator|( E a, E b ) noexcept
    {
        using U = std::underlying_type_t<E>;
        return static_cast<E>( static_cast<U>( a ) | static_cast<U>( b ) );
    }

    template <class E>
        requires enable_flags<E>::value
    constexpr E& operator|=( E& a, E b ) noexcept
    {
        a = a | b;
        return a;
    }

    template <class E>
        requires enable_flags<E>::value
    constexpr bool has_flag( E value, E flag ) noexcept
    {
        using U = std::underlying_type_t<E>;
        return ( static_cast<U>( value ) & static_cast<U>( flag ) ) != 0;
    }

    enum class buffer_usage : u32
    {
        none = 0,
        shader_resource = 1u << 0,    // シェーダーから ByteAddressBuffer として読む(バインドレス)
        unordered_access = 1u << 1,   // シェーダーから RWByteAddressBuffer として書く(set_unordered_access で u0〜 に設定)
        index = 1u << 2,              // インデックスバッファ(インデックスは 32bit)
        indirect_argument = 1u << 3,  // ExecuteIndirect の引数のバッファ
    };
    template <>
    struct enable_flags<buffer_usage> : std::true_type
    {
    };

    enum class memory_type : u8
    {
        gpu,        // GPU だけが使うメモリ(初めのデータは copy キューで送る)
        upload,     // CPU から書き込めるメモリ(いつもマップしている)
        readback,   // GPU から CPU へ読み戻す(常時マップ。copy_buffer のコピー先だけに使い、ずっと copy_dest のまま。
                    // usage は none。書いたフレームの GPU が終わってから mapped_data() を読む)
    };

    struct buffer_desc
    {
        u64 size = 0;   // バイト数(shader_resource の場合は 4 の倍数)
        buffer_usage usage = buffer_usage::shader_resource;
        memory_type memory = memory_type::gpu;
        std::string_view debug_name;
        memory_handle placement;   // 有効なら、このメモリの placement_offset に置く(memory_type::gpu のみ。エイリアシング用)
        u64 placement_offset = 0;
    };

    // リソースの状態(D3D12 の従来のリソースステート)。読み取りの状態は | で組み合わせられる。
    // GPU 専用バッファは各フレームの先頭で common に戻っている(D3D12 の暗黙の状態遷移)。
    // テクスチャの状態はフレームをまたいで残る。
    enum class resource_state : u32
    {
        common = 0,                   // 共通の状態(バックバッファを画面に出すときもこれ)
        copy_dest = 1u << 0,
        copy_source = 1u << 1,
        shader_resource = 1u << 2,    // シェーダーから読む(すべてのシェーダーステージ)
        index_buffer = 1u << 3,
        unordered_access = 1u << 4,
        indirect_argument = 1u << 5,
        render_target = 1u << 6,
        depth_write = 1u << 7,
        depth_read = 1u << 8,
        compute_shader_resource = 1u << 9,   // compute シェーダーからの読み取りだけ(compute キューで使える読み取りの状態)
        resolve_source = 1u << 10,    // MSAA のテクスチャを resolve() で読む
        resolve_dest = 1u << 11,      // resolve() の書き先
        present = common,
    };
    template <>
    struct enable_flags<resource_state> : std::true_type
    {
    };

    // compute キュー(のコマンドリスト)で遷移の前後に使える状態だけか
    constexpr bool is_compute_queue_state( resource_state state ) noexcept
    {
        constexpr u32 allowed = static_cast<u32>( resource_state::copy_dest ) | static_cast<u32>( resource_state::copy_source ) |
                                static_cast<u32>( resource_state::unordered_access ) |
                                static_cast<u32>( resource_state::indirect_argument ) |
                                static_cast<u32>( resource_state::compute_shader_resource );
        return ( static_cast<u32>( state ) & ~allowed ) == 0;
    }

    // レンダーパスの開始時に、ターゲットの中身をどうするか
    enum class load_op : u8
    {
        load,      // 前の中身を残す
        clear,     // 指定した値で消す
        discard,   // 前の中身は要らない(全体を上書きするとき)
    };

    enum class texture_usage : u32
    {
        none = 0,
        shader_resource = 1u << 0,
        render_target = 1u << 1,
        depth_stencil = 1u << 2,
        unordered_access = 1u << 3,   // シェーダーから RWTexture2D として書く(sRGB の形式は不可)
    };
    template <>
    struct enable_flags<texture_usage> : std::true_type
    {
    };

    enum class texture_dimension : u8
    {
        texture_2d,   // Texture2D(array_size が 2 以上なら Texture2DArray)
        cube,         // キューブマップ(array_size = 6。面の順は +X、-X、+Y、-Y、+Z、-Z。TextureCube g_cube_textures[] で読む)
    };

    struct texture_desc
    {
        u32 width = 1;
        u32 height = 1;
        format texture_format = format::unknown;
        texture_usage usage = texture_usage::shader_resource;
        std::array<float, 4> clear_color = { 0.0f, 0.0f, 0.0f, 0.0f };
        float clear_depth = 0.0f;   // 深度を消す値(reversed-Z なので、遠くを表す 0 にするのが普通)
        texture_dimension dimension = texture_dimension::texture_2d;
        u32 array_size = 1;         // 2 以上はテクスチャ配列(深度とキューブマップのみ。Texture2DArray g_texture_arrays[] で読む)
        u32 mip_levels = 1;         // 2 以上は mip 付き(深度・レンダーターゲット以外。UAV なら mip ごとに UAV を作る)
        // 1 ピクセルの見本の数(MSAA。1 / 2 / 4 / 8)。2 以上は描く先(render_target か depth_stencil)で、mip 1・配列 1・UAV 無し・
        // 初期データ無し。shader_resource を付ければシェーダーから見本ごとに読める(Texture2DMS g_ms_textures[]。番号は
        // bindless_index())。平均でよければ resolve() で見本の数 1 のテクスチャにする。
        // 対応している数は device::supports_sample_count() で調べる
        u32 sample_count = 1;
        std::string_view debug_name;
        // 有効なら、このメモリの memory_offset に置く(placed resource。メモリは所有しない。エイリアシング用)。
        // 他のリソースと重なる場所に置いたら、使い始めに aliasing バリアを入れ、レンダーターゲット・深度なら
        // クリアか discard で初期化してから使う
        memory_handle memory;
        u64 memory_offset = 0;
    };
    inline constexpr u32 max_texture_array_size = 8;
    inline constexpr u32 max_texture_mip_levels = 16;
    inline constexpr u32 max_texture_uav_mip_levels = 8;   // UAV を作れる mip の数の上限
    inline constexpr u32 max_sample_count = 8;

    constexpr bool is_valid_sample_count( u32 count ) noexcept { return count == 1 || count == 2 || count == 4 || count == 8; }

    // texture_desc の見本の数(MSAA)の条件に合わなければ、その理由(D3D12 の実装と偽の rhi が同じものを使う)
    constexpr std::optional<std::string_view> sample_count_error( const texture_desc& desc ) noexcept
    {
        if( !is_valid_sample_count( desc.sample_count ) )
        {
            return "見本の数(sample_count)は 1 / 2 / 4 / 8 にしてください";
        }
        const bool target = has_flag( desc.usage, texture_usage::render_target ) || has_flag( desc.usage, texture_usage::depth_stencil );
        const bool unordered = has_flag( desc.usage, texture_usage::unordered_access );
        if( desc.sample_count > 1 && ( !target || unordered || desc.dimension != texture_dimension::texture_2d || desc.array_size > 1 || desc.mip_levels > 1 ) )
        {
            return "MSAA のテクスチャ(sample_count が 2 以上)は描く先(render_target か depth_stencil)で、UAV 無し・mip 1・配列 1 にしてください"
                   "(シェーダーでは Texture2DMS として読む)";
        }
        return std::nullopt;
    }

    // 初期データ(create_texture)。スライス(キューブマップなら面)ごとに全 mip を並べる(D3D12 のサブリソースの順)。mip ごとに、行(ブロック圧縮ならブロックの行)を row_pitch バイトずつ詰めたもの
    struct texture_subresource_data
    {
        std::span<const std::byte> data;
        u32 row_pitch = 0;
        u32 rows = 0;
    };

    // sRGB の形式を、同じ格納形式で sRGB の変換をしない形式にする(それ以外はそのまま)
    constexpr format without_srgb( format value ) noexcept
    {
        switch( value )
        {
        case format::r8g8b8a8_unorm_srgb: return format::r8g8b8a8_unorm;
        case format::b8g8r8a8_unorm_srgb: return format::b8g8r8a8_unorm;
        case format::bc7_unorm_srgb: return format::bc7_unorm;
        default: return value;
        }
    }

    // 色の合成(すべてのレンダーターゲットで共通)
    enum class blend_mode : u8
    {
        none,                  // 混ぜずに上書きする
        premultiplied_alpha,   // dst = src + dst × (1 - src.a)。src は不透明度を掛けた色(アルファも同じ式)
        additive,              // 加算(dst = src + dst)
        max,                   // dst = max( src, dst )(成分ごと。アルファも)
    };

    constexpr bool is_block_compressed( format value ) noexcept
    {
        return value == format::bc5_unorm || value == format::bc7_unorm || value == format::bc7_unorm_srgb || value == format::bc6h_ufloat;
    }

    // 深度テストの比べ方(reversed-Z)
    enum class compare_op : u8
    {
        greater_equal,   // 手前(深度が大きい)なら通す
        always,          // いつも通す(深度を上書きする全画面の描画など)
        equal,           // 深度が同じなら通す(深度のプリパスの後で、同じ位置を描き直すとき)
    };

    struct graphics_pipeline_desc
    {
        std::span<const std::byte> vertex_shader;
        std::span<const std::byte> pixel_shader;

        // レンダーターゲットの形式。先頭から詰めて書き、使わない所は format::unknown のままにする
        std::array<format, 8> render_target_formats = {};
        format depth_format = format::unknown;

        primitive_topology topology = primitive_topology::triangle_list;
        cull_mode cull = cull_mode::back;   // 描かない面(表面は反時計回り。glTF と同じ)

        blend_mode blend = blend_mode::none;

        bool depth_test = false;            // 深度テストをする(比べ方は depth_compare。reversed-Z)
        compare_op depth_compare = compare_op::greater_equal;
        bool depth_write = false;
        bool depth_clip = true;             // false にすると近平面・遠平面で切らずに深度を [0, 1] に押し込む(シャドウマップ用)

        // ラスタライザーの深度バイアス(reversed-Z なので、奥へずらすには負の値)
        i32 depth_bias = 0;
        float slope_scaled_depth_bias = 0.0f;
        float depth_bias_clamp = 0.0f;

        u32 sample_count = 1;   // 描く先の見本の数(MSAA。描く先のテクスチャの sample_count と同じにする)

        std::string_view debug_name;
    };

    struct compute_pipeline_desc
    {
        std::span<const std::byte> compute_shader;
        std::string_view debug_name;
    };

    // ExecuteIndirect の引数の種類。引数バッファの1コマンドは、arguments の順に詰めて並べる
    enum class indirect_argument_type : u8
    {
        draw,           // 描画(indirect_draw。16 バイト)
        draw_indexed,   // indirect_draw_indexed(20 バイト)
        dispatch,       // ディスパッチ(indirect_dispatch。12 バイト)
        index_buffer,   // indirect_index_buffer_view(16 バイト)
        constants,      // b0 のルート定数の一部(4 × constant_count バイト)
    };

    struct indirect_argument
    {
        indirect_argument_type type = indirect_argument_type::draw;
        u32 constant_offset = 0;   // constants のとき: b0 の何番目の値から書き換えるか
        u32 constant_count = 0;    // constants のとき: 書き換える 32bit の値の数
    };

    struct command_signature_desc
    {
        std::span<const indirect_argument> arguments;
        u32 stride = 0;   // 1 コマンドのバイト数(0 なら引数を詰めた大きさ)
        std::string_view debug_name;
    };

    // 引数バッファに書くデータ(D3D12 の構造体と同じ並び。シェーダーからも同じ並びで書く)
    struct indirect_draw
    {
        u32 vertex_count = 0;
        u32 instance_count = 0;
        u32 first_vertex = 0;
        u32 first_instance = 0;
    };
    static_assert( sizeof( indirect_draw ) == 16 );

    struct indirect_draw_indexed
    {
        u32 index_count = 0;
        u32 instance_count = 0;
        u32 first_index = 0;
        i32 base_vertex = 0;
        u32 first_instance = 0;
    };
    static_assert( sizeof( indirect_draw_indexed ) == 20 );

    struct indirect_dispatch
    {
        u32 x = 0;
        u32 y = 0;
        u32 z = 0;
    };
    static_assert( sizeof( indirect_dispatch ) == 12 );

    // インデックスのバッファを ExecuteIndirect で切り替えるための16バイト(device::index_buffer_view() が埋める)。
    // 中身は API ごとの形(D3D12 では D3D12_INDEX_BUFFER_VIEW)なので、使う側は読まずに、そのまま GPU のバッファへコピーする
    struct indirect_index_buffer_view
    {
        std::array<u32, 4> bits = {};
    };
    static_assert( sizeof( indirect_index_buffer_view ) == 16 );

    // 起動時に調べた GPU の機能
    struct device_caps
    {
        std::string adapter_name;
        u64 dedicated_video_memory = 0;

        u32 feature_level = 0;            // Direct3D の機能レベル(例: 0xc100 = 12_1)
        u32 shader_model = 0;             // 使えるシェーダーモデル(例: 0x66 = 6.6)
        u32 resource_binding_tier = 0;
        u32 resource_heap_tier = 0;
        u32 root_signature_version = 0;   // ルートシグネチャのバージョン(0x10 = 1.0、0x11 = 1.1)

        bool enhanced_barriers = false;
        u32 raytracing_tier = 0;          // DXR: 0 = 無し、0x10 = 1.0、0x11 = 1.1
        bool mesh_shader = false;
        bool wave_ops = false;
        bool tearing = false;             // DXGI_FEATURE_PRESENT_ALLOW_TEARING

        // compute シェーダーから RayQuery で光線を飛ばせる(DXR 1.1 とシェーダーモデル 6.5)。加速構造を作れるのもこのときだけ
        bool inline_raytracing() const noexcept { return raytracing_tier >= 0x11 && shader_model >= 0x65; }
    };

    // ---- レイトレーシング(DXR 1.1 のインライン。ne/raytracing.hlsli)
    //
    // 加速構造は、UAV を許した GPU 専用のバッファに置き、ずっと加速構造の状態のまま使う(遷移しない)。
    //     1. device::blas_sizes() / tlas_sizes() で大きさを問い合わせる
    //     2. create_acceleration_structure() で作り、作業用のバッファ(unordered_access)を用意する
    //     3. command_context::build_blas() / build_tlas() で作る。作り終えてから読む(か、作業用のバッファを使い回す)前に uav_barrier()
    //     4. TLAS は bindless_index() の番号でシェーダーから引く(g_acceleration_structures[])

    enum class acceleration_structure_kind : u8
    {
        bottom_level,   // 三角形の組を持つ加速構造(BLAS)
        top_level,      // BLAS を置いたインスタンスの組を持つ加速構造(TLAS)
    };

    enum class acceleration_structure_flags : u8
    {
        none = 0,
        prefer_fast_trace = 1u << 0,   // 作るのは遅くてよいので、光線を速く引けるようにする
        prefer_fast_build = 1u << 1,   // 速く作れるようにする(毎フレーム作り直すもの)
        allow_update = 1u << 2,        // 作り直さずに更新(refit)できるようにする
    };
    template <>
    struct enable_flags<acceleration_structure_flags> : std::true_type
    {
    };

    // BLAS の三角形の組 1 つ。位置は float3 の並び(頂点の間隔 vertex_stride)、インデックスは 32 ビット。
    // どちらのバッファも shader_resource の状態であること
    struct blas_geometry
    {
        buffer_handle vertices;
        u64 vertex_offset = 0;   // 頂点のバッファの中の始まり(バイト。4 の倍数)
        u32 vertex_count = 0;
        u32 vertex_stride = 12;  // 頂点と頂点の間隔(バイト。4 の倍数)
        buffer_handle indices;
        u64 index_offset = 0;    // インデックスのバッファの中の始まり(バイト。4 の倍数)
        u32 index_count = 0;     // インデックスの数(3 の倍数)
        bool opaque = true;      // false なら、RayQuery の候補として返す(アルファで抜く)
    };

    struct blas_desc
    {
        std::span<const blas_geometry> geometries;
        acceleration_structure_flags flags = acceleration_structure_flags::prefer_fast_trace;
    };

    enum class raytracing_instance_flags : u8
    {
        none = 0,
        triangle_cull_disable = 1u << 0,   // 三角形の裏も表も当てる(両面)
        triangle_front_counterclockwise = 1u << 1,
        force_opaque = 1u << 2,
        force_non_opaque = 1u << 3,
    };
    template <>
    struct enable_flags<raytracing_instance_flags> : std::true_type
    {
    };

    // TLAS のインスタンス 1 つ(D3D12_RAYTRACING_INSTANCE_DESC と同じ並び。GPU のバッファに並べて build_tlas() に渡す)
    struct raytracing_instance
    {
        float transform[ 3 ][ 4 ] = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 } };   // オブジェクト → ワールドの行列(行優先の 3×4)
        u32 id_and_mask = 0xFF000000u;          // 下位 24 ビットが番号(InstanceID())、上位 8 ビットがマスク
        u32 contribution_and_flags = 0;         // 下位 24 ビットは使わない(インラインでは 0)、上位 8 ビットが raytracing_instance_flags
        u64 blas_address = 0;                   // device::acceleration_structure_address()

        void set_id( u32 instance_id ) noexcept { id_and_mask = ( id_and_mask & 0xFF000000u ) | ( instance_id & 0x00FFFFFFu ); }
        void set_mask( u8 mask ) noexcept { id_and_mask = ( id_and_mask & 0x00FFFFFFu ) | ( u32{ mask } << 24 ); }
        void set_flags( raytracing_instance_flags value ) noexcept
        {
            contribution_and_flags = ( contribution_and_flags & 0x00FFFFFFu ) | ( static_cast<u32>( value ) << 24 );
        }
        u32 id() const noexcept { return id_and_mask & 0x00FFFFFFu; }
        raytracing_instance_flags flags() const noexcept { return static_cast<raytracing_instance_flags>( contribution_and_flags >> 24 ); }
    };
    static_assert( sizeof( raytracing_instance ) == 64, "D3D12_RAYTRACING_INSTANCE_DESC と同じ 64 バイト" );

    struct acceleration_structure_sizes
    {
        u64 structure = 0; // 加速構造の大きさ(バイト)
        u64 scratch = 0;   // 作るときに要る作業用のバッファの大きさ(バイト)
        u64 update_scratch = 0;   // 更新するときの作業用のバッファの大きさ(allow_update のとき)
    };

    struct acceleration_structure_desc
    {
        acceleration_structure_kind kind = acceleration_structure_kind::bottom_level;
        u64 size = 0;   // acceleration_structure_sizes::result 以上
        std::string_view debug_name;
    };

    inline constexpr u64 acceleration_structure_alignment = 256;   // 加速構造と作業用のバッファの先頭の揃え(バイト)
    inline constexpr u64 raytracing_instance_alignment = 16;       // インスタンスの並び(raytracing_instance の配列)の先頭の揃え(バイト)
}
