#pragma once

// コマンドの記録(command_context): バリア、レンダーパス、描く・ディスパッチ・コピーの命令。

#include "ne/core/assert.h"
#include "ne/rhi/types.h"

#include <array>
#include <cstddef>
#include <span>
#include <type_traits>
#include <variant>

namespace ne::rhi
{
    class swap_chain;

    // コマンドが対象にするリソース1つ: バッファ・テクスチャ・スワップチェーンの今のバックバッファのどれか(か、空)
    class resource_ref
    {
    public:
        resource_ref() noexcept = default;   // 空の参照を作る(何も指さない)
        resource_ref( buffer_handle handle ) noexcept : m_value( handle ) {}
        resource_ref( texture_handle handle ) noexcept : m_value( handle ) {}
        static resource_ref back_buffer( swap_chain& target ) noexcept { return resource_ref( &target ); }

        // その種類でなければ空(無効なハンドル / nullptr)
        buffer_handle buffer() const noexcept { return get<buffer_handle>(); }
        texture_handle texture() const noexcept { return get<texture_handle>(); }
        swap_chain* back_buffer_of() const noexcept { return get<swap_chain*>(); }

        // 空か、無効なハンドルなら false
        explicit operator bool() const noexcept
        {
            return std::visit( []( const auto& v ) -> bool {
                if constexpr( std::is_same_v<std::decay_t<decltype( v )>, std::monostate> )
                {
                    return false;
                }
                else
                {
                    return static_cast<bool>( v );
                }
            }, m_value );
        }

        // 種類ごとに fn を呼ぶ(fn( buffer_handle ) / fn( texture_handle ) / fn( swap_chain* ) / fn( std::monostate ))
        template <class Fn>
        decltype( auto ) visit( Fn&& fn ) const
        {
            return std::visit( std::forward<Fn>( fn ), m_value );
        }

    private:
        explicit resource_ref( swap_chain* target ) noexcept : m_value( target ) {}

        template <class T>
        T get() const noexcept
        {
            const T* value = std::get_if<T>( &m_value );
            return value ? *value : T{};
        }

        std::variant<std::monostate, buffer_handle, texture_handle, swap_chain*> m_value;
    };

    // レンダーパスの色のターゲット。target はテクスチャか resource_ref::back_buffer()
    struct color_attachment
    {
        resource_ref target;
        load_op load = load_op::clear;
        std::array<float, 4> clear_color = { 0.0f, 0.0f, 0.0f, 0.0f };
        // true なら、sRGB の形式でも sRGB の変換をしないビュー(格納形式そのまま)で書く。バックバッファだけで使える
        // (sRGB の値のまま混ぜる UI など)。パイプラインの形式は rhi::without_srgb() にする
        bool raw_view = false;
    };

    struct depth_attachment
    {
        texture_handle texture;          // 深度のテクスチャ(無効なら深度を使わない)
        load_op load = load_op::clear;
        float clear_depth = 0.0f;        // 深度を消す値(reversed-Z なので、遠くを表す 0 にするのが普通)
        bool read_only = false;
        u32 array_slice = 0;             // テクスチャ配列の何番目に描くか(クリアもそのスライスだけ)
    };

    // 描く範囲(ピクセル。左上が原点)
    struct viewport
    {
        u32 x = 0;
        u32 y = 0;
        u32 width = 0;
        u32 height = 0;
    };

    // ターゲットはあらかじめ render_target / depth_write(read_only なら depth_read)の状態にしておく
    struct render_pass_desc
    {
        std::span<const color_attachment> colors;   // 色のターゲット(最大 max_color_attachments 個。SV_Target0 から順)
        depth_attachment depth;
    };

    // UAV テーブルの1つ分: バッファか、テクスチャの mip 1 つ。空なら null ディスクリプタ
    struct unordered_access_view
    {
        static unordered_access_view of( buffer_handle buffer ) noexcept { return { resource_ref( buffer ), 0 }; }
        static unordered_access_view of( texture_handle texture, u32 level = 0 ) noexcept { return { resource_ref( texture ), level }; }

        resource_ref resource;   // UAV にするリソース(バッファかテクスチャ)
        u32 mip = 0;             // テクスチャのとき、UAV にする mip の番号
    };

    // バリア1つ。作るのは transition() / uav() / aliasing() で
    struct resource_barrier
    {
        enum class type : u8
        {
            transition,   // 状態を before から after へ変える
            uav,          // 同じ UAV への書き込みどうしの順序を保つ
            aliasing,     // 同じメモリに置いた別のリソースから、このリソースへ使い替える
        };

        static resource_barrier transition( resource_ref target, resource_state from, resource_state to ) noexcept
        {
            return { target, type::transition, from, to };
        }
        static resource_barrier uav( resource_ref target ) noexcept { return { target, type::uav }; }
        static resource_barrier aliasing( resource_ref target ) noexcept { return { target, type::aliasing }; }

        resource_ref resource;
        type kind = type::transition;
        resource_state before = resource_state::common;   // transition のときの、変える前の状態
        resource_state after = resource_state::common;
    };

    // コマンド記録(graphics キュー)。device::begin_frame() から受け取る。
    //
    // ルート引数(定数、CBV、UAV テーブル)は、最後に set_pipeline() したパイプラインの種類
    // (グラフィックス / コンピュート)の側に設定される。先にパイプラインを設定すること。
    //
    // 全シェーダー共通のルートシグネチャ:
    //   b0 space0 : ルート定数(最大 max_root_constants 個の 32bit 値)
    //   b1 space0 : ルート CBV
    //   b2 space0 : ルート CBV(ビューごとの共通の定数。set_view_constants())
    //   t0 space1 : 境界なしの SRV テーブル(バインドレス、ByteAddressBuffer)
    //   t0 space2 : 境界なしの SRV テーブル(バインドレス、Texture2D)
    //   t0 space3 : 境界なしの SRV テーブル(バインドレス、Texture2DArray)
    //   t0 space4 : 境界なしの SRV テーブル(バインドレス、TextureCube)
    //   u0 space0 : UAV テーブル(uav_table_size 個)
    //   s0〜s3    : 静的サンプラー(線形・繰り返し、線形・端、点・繰り返し、点・端)
    //   s4        : 比較サンプラー(線形、端、GREATER_EQUAL。reversed-Z のシャドウマップ用)
    //   s5        : 異方性 16、繰り返し(マテリアルのテクスチャ用)
    class command_context final : non_copyable
    {
    public:
        static constexpr u32 max_root_constants = 16;
        static constexpr u32 uav_table_size = 16;
        static constexpr u32 max_color_attachments = 8;

        struct impl;

        // レンダーパスを始める(ターゲットの設定、load_op の処理、ビューポートとシザーを全体に設定)。
        // バリアは入れない(レンダーグラフが入れる)
        void begin_render_pass( const render_pass_desc& desc );

        void end_render_pass();

        // レンダーパスの中で、描く範囲(ビューポートとシザー)を変える。次の begin_render_pass() で全体に戻る
        void set_viewport( const viewport& area );

        void set_pipeline( pipeline_handle pipeline );   // パイプラインを置く(グラフィックスでもコンピュートでもよい。ルートの引数はこの後に置く)

        void set_constants( std::span<const u32> values, u32 offset = 0 );

        template <class T>
        void set_constants( const T& value, u32 offset = 0 )
        {
            static_assert( std::is_trivially_copyable_v<T> );
            static_assert( sizeof( T ) % 4 == 0 );
            static_assert( sizeof( T ) / 4 <= max_root_constants );
            set_constants( std::span<const u32>( reinterpret_cast<const u32*>( &value ), sizeof( T ) / 4 ), offset );
        }

        // b1 のルート CBV に、このフレーム用の領域へコピーした定数を設定する(256 バイト境界に揃える)
        void set_constant_buffer( std::span<const std::byte> data );

        template <class T>
        void set_constant_buffer( const T& value )
        {
            static_assert( std::is_trivially_copyable_v<T> );
            set_constant_buffer( std::span<const std::byte>( reinterpret_cast<const std::byte*>( &value ), sizeof( T ) ) );
        }

        // b2 のルート CBV に、ビューごとの共通の定数(shader::view_constants。device::upload_constants() でコピーしたもの)を置く。
        // 描画とコンピュートの両方の側に置き(compute キューのリストはコンピュートの側だけ)、set_pipeline() をまたいで残り、
        // device::submit() で開き直したリストにも置き直す。次の set_view_constants() か、フレームの終わりまで有効
        void set_view_constants( frame_constants constants );

        void set_index_buffer( buffer_handle buffer );   // インデックスバッファを置く(インデックスは 32bit)

        // u0〜 の UAV テーブルに、unordered_access のバッファ(RWByteAddressBuffer)やテクスチャ(RWTexture2D)を並べる。
        // 残りの番号は null ディスクリプタで埋める(このフレームのリング領域にコピーする)
        void set_unordered_access( std::span<const buffer_handle> buffers );
        void set_unordered_access( std::span<const unordered_access_view> views );

        // 状態遷移をまとめて発行する(レンダーグラフが使う)
        void barriers( std::span<const resource_barrier> list );

        // バッファの状態を 1 つ変えるバリアを置く
        void barrier( buffer_handle buffer, resource_state before, resource_state after );

        // 同じ UAV のバッファへの書き込みどうしの順序を保つバリアを置く
        void uav_barrier( buffer_handle buffer );
        // 加速構造を作り終えてから読む(引く・TLAS に入れる)までの順序を保証する
        void uav_barrier( acceleration_structure_handle structure );

        // 加速構造を作る(レンダーパスの外。graphics キューか compute キュー)。dst は desc / インスタンスの数で問い合わせた大きさ以上、
        // scratch は unordered_access の状態のバッファ(scratch_offset から大きさ分。acceleration_structure_alignment に揃える)。
        // BLAS の頂点・インデックスと、TLAS のインスタンスの並び(raytracing_instance)は shader_resource の状態
        void build_blas( acceleration_structure_handle dst, const blas_desc& desc, buffer_handle scratch, u64 scratch_offset = 0 );
        // 作った BLAS を、同じ三角形の組の数と頂点・インデックスの数のまま新しい頂点に合わせ直す(refit。その場で)。dst は
        // allow_update を付けて作ったもの、desc.flags も同じ、scratch は update_scratch の大きさ
        void update_blas( acceleration_structure_handle dst, const blas_desc& desc, buffer_handle scratch, u64 scratch_offset = 0 );
        void build_tlas( acceleration_structure_handle dst, buffer_handle instances, u64 instance_offset, u32 instance_count, buffer_handle scratch,
                         u64 scratch_offset = 0, acceleration_structure_flags flags = acceleration_structure_flags::prefer_fast_trace );

        // 描く先にできるテクスチャの内容を捨てて、使える状態にする(D3D12 は、描く先にできるテクスチャを
        // クリアか discard で初期化してから使うことを求める)。render_target か depth_write の状態で呼ぶ。レンダーグラフが使う
        void discard( texture_handle texture );

        // MSAA のテクスチャ src の見本を平均して、見本の数 1 の dst に書く(ResolveSubresource)。形式と大きさは同じにする。
        // src は resolve_source、dst は resolve_dest の状態で呼ぶ
        void resolve( texture_handle dst, texture_handle src );

        // このフレームの一時領域を経由して、GPU 専用バッファの一部を書き換える。
        // 呼ぶ前に dst を copy_dest にしておくこと
        void update_buffer( buffer_handle dst, u64 dst_offset, std::span<const std::byte> data );
        // バッファの一部をコピーする。dst は GPU 専用のバッファで copy_dest の状態。src は upload ヒープのバッファ(状態は持たない)
        // か、copy_source の状態の GPU 専用のバッファ
        void copy_buffer( buffer_handle dst, u64 dst_offset, buffer_handle src, u64 src_offset, u64 size );

        void draw( u32 vertex_count, u32 instance_count = 1, u32 first_vertex = 0, u32 first_instance = 0 );

        // base_vertex は使わない(SV_VertexID に含まれるかどうかが分かりにくいため、インデックスに焼き込む)
        void draw_indexed( u32 index_count, u32 instance_count = 1, u32 first_index = 0, u32 first_instance = 0 );

        void dispatch( u32 x, u32 y = 1, u32 z = 1 );

        // 引数バッファ(indirect_argument 状態)の内容で、最大 max_count 個のコマンドを実行する。
        // count_buffer を渡すと、実際の個数をそこ(u32)から読む
        void execute_indirect( command_signature_handle signature, u32 max_count, buffer_handle arguments,
                               u64 arguments_offset = 0, buffer_handle count_buffer = {}, u64 count_offset = 0 );

        // GPU の時間の計測。begin_timer() から end_timer() までの GPU の時間が、frames_in_flight フレーム後に
        // device::timer_results() で読める。同じコマンドリスト(同じキュー)の、レンダーパスの外で呼ぶ。
        // 計測できない(GPU が対応していない、そのフレームのタイマーを使い切った)ときは無効なタイマーを返し、
        // end_timer() は無効なタイマーを無視する
        gpu_timer begin_timer();
        void end_timer( gpu_timer timer );

        // 実装から作る(内部用)
        explicit command_context( impl& context_impl ) : m_impl( context_impl ) {}
        impl& internal() noexcept { return m_impl; }

    private:
        impl& m_impl;
    };
}
