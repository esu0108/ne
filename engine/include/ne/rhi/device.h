#pragma once

// GPU デバイス(rhi::device。D3D12): リソースとパイプラインの作成、フレームの開始と提出。

#include "ne/core/result.h"
#include "ne/rhi/types.h"

#include <cstddef>
#include <memory>
#include <span>
#include <type_traits>

namespace ne::rhi
{
    class command_context;
    class swap_chain;
    struct swap_chain_desc;

    struct device_desc
    {
        bool debug_layer = is_debug_build;        // D3D12 のデバッグレイヤーを使う
        bool gpu_based_validation = false;        // GPU-based validation(重いので既定は OFF)
        bool dred = is_debug_build;               // デバイスが失われたときの原因を調べる仕組み(DRED)を使う
    };

    // GPU デバイス。プロセスに1つだけ作り、すべてのウィンドウ(スワップチェーン)で共有する。
    //
    // フレームの流れ:
    //     command_context& ctx = device.begin_frame();
    //     ...   // レンダーグラフ(render::renderer)が ctx に記録する。スワップチェーンのバックバッファもグラフのリソース
    //     device.end_frame();   // 送信して、描画したスワップチェーンを Present する
    //
    // 描画が不要なフレームでは begin_frame() を呼ばなくてよい。
    //
    // スレッド: フレーム(begin_frame() から end_frame() まで)と command_context は 1 つのスレッド(描画スレッド)から使う。
    // リソースの作成・破棄とハンドルの問い合わせ(bindless_index など)は、どのスレッドから呼んでもよい。内部のロックで排他し、
    // 描画スレッドはフレームの間ずっとロックを持つので、ほかのスレッドからの呼び出しは描画中のフレームが終わるまで待つ
    // (大きさが変わったときの作り直しなど、たまに呼ぶものに使う)。
    // frame_number()・timer_results()・gpu_frame_time_ms() はロックを取らないので描画スレッドから呼ぶ
    class device final : non_copyable
    {
    public:
        struct impl;

        static result<std::unique_ptr<device>> create( const device_desc& desc = {} );
        ~device();

        const device_caps& caps() const noexcept;

        result<std::unique_ptr<swap_chain>> create_swap_chain( const swap_chain_desc& desc );

        result<pipeline_handle> create_graphics_pipeline( const graphics_pipeline_desc& desc );
        result<pipeline_handle> create_compute_pipeline( const compute_pipeline_desc& desc );
        void destroy( pipeline_handle pipeline );   // パイプラインを壊す(GPU が使い終わってから解放する)

        // ExecuteIndirect の引数の形。constants を含む場合は共通のルートシグネチャに結び付ける
        result<command_signature_handle> create_command_signature( const command_signature_desc& desc );
        void destroy( command_signature_handle signature );

        // バッファ。initial_data を渡すと copy キューで転送する(graphics キューは転送の完了を GPU 上で待つ)
        result<buffer_handle> create_buffer( const buffer_desc& desc, std::span<const std::byte> initial_data = {} );
        void destroy( buffer_handle buffer );

        // shader_resource のバッファのバインドレス番号(シェーダーの g_buffers[] の添字)
        u32 bindless_index( buffer_handle buffer ) const noexcept;
        u32 bindless_index( texture_handle texture ) const noexcept;   // Texture2D g_textures[] : register( t0, space2 )
        texture_desc texture_description( texture_handle texture ) const noexcept;
        static resource_state texture_initial_state( const texture_desc& desc ) noexcept;   // desc で作ったテクスチャの、作った直後の状態
        // 描く先にできる形式 f の MSAA で、見本の数 count(2 / 4 / 8)を使えるか(1 はいつも true)
        bool supports_sample_count( format f, u32 count ) const noexcept;

        // index のバッファを ExecuteIndirect で切り替えるための値(32bit インデックス)
        indirect_index_buffer_view index_buffer_view( buffer_handle buffer ) const noexcept;

        // memory_type::upload のバッファの書き込み先、memory_type::readback のバッファの読み出し元
        std::byte* mapped_data( buffer_handle buffer ) const noexcept;

        // テクスチャ。initial_data: mip ごとの初期データ(copy キューで転送する。ブロック圧縮の形式は必須)。
        // 転送後のテクスチャは COMMON で、シェーダーから読むと暗黙に SRV へ遷移する
        result<texture_handle> create_texture( const texture_desc& desc,
                                               std::span<const texture_subresource_data> initial_data = {} );
        void destroy( texture_handle texture );

        // エイリアシング用の GPU メモリ。texture_desc::memory / buffer_desc::placement で、この中にリソースを置く。
        // 中に置いたリソースを先に destroy すること
        memory_requirements texture_memory_requirements( const texture_desc& desc ) const;
        memory_requirements buffer_memory_requirements( const buffer_desc& desc ) const;
        result<memory_handle> create_memory( u64 size, memory_category category, std::string_view debug_name = {} );
        void destroy( memory_handle memory );

        // レイトレーシングの加速構造(caps().inline_raytracing() のときだけ。そうでなければエラー / 0)。types.h の説明を見ること
        acceleration_structure_sizes blas_sizes( const blas_desc& desc ) const;
        acceleration_structure_sizes tlas_sizes( u32 instance_count, acceleration_structure_flags flags = acceleration_structure_flags::prefer_fast_trace ) const;
        result<acceleration_structure_handle> create_acceleration_structure( const acceleration_structure_desc& desc );
        void destroy( acceleration_structure_handle structure );   // 加速構造を壊す(GPU が使い終わってから解放する)
        u64 acceleration_structure_address( acceleration_structure_handle structure ) const noexcept;   // raytracing_instance::blas_address
        // TLAS のバインドレス番号(シェーダーの g_acceleration_structures[] の添字。BLAS は無効な番号)
        u32 bindless_index( acceleration_structure_handle structure ) const noexcept;

        command_context& begin_frame();
        void end_frame();   // 残りを送信して present する。compute キューの作業があれば、その完了も待つ

        // 非同期コンピュート(begin_frame() と end_frame() の間で使う)
        // - compute_context(): このフレームの compute キューのコマンドリスト(初回に開く。描画・レンダーパスは使えない)
        // - submit(): 記録したコマンドを送信してシグナルし、その値を返す。リストは開き直すので続けて記録できる。
        //   レンダーパスの中では呼べない。バッファの状態は送信の完了で common に戻る(D3D12 の暗黙の状態遷移)
        // - queue_wait(): waiter のキューで、以後に送信するコマンドの前に signaler の値まで GPU 上で待つ
        command_context& compute_context();
        u64 submit( queue_type queue );
        void queue_wait( queue_type waiter, queue_type signaler, u64 value );

        // 定数をこのフレームの一時領域にコピーする(begin_frame() と end_frame() の間。描画スレッドから)。
        // 返した値は、このフレームの間どちらのキューの command_context でも置ける。失敗すれば空
        frame_constants upload_constants( std::span<const std::byte> data );

        template <class T>
        frame_constants upload_constants( const T& value )
        {
            static_assert( std::is_trivially_copyable_v<T> );
            return upload_constants( std::span<const std::byte>( reinterpret_cast<const std::byte*>( &value ), sizeof( T ) ) );
        }

        // 提出したフレームの数
        u64 frame_number() const noexcept;

        // GPU の時間の計測の結果。frames_in_flight フレーム前(GPU の完了を待ち終えた最新のフレーム)のもので、
        // begin_frame() で更新される
        gpu_timer_results timer_results() const noexcept;

        // GPU でのフレームの時間(graphics キューの最初のコマンドから最後のコマンドまで。compute キューの待ちを含む)。
        // timer_results() と同じフレームの値。まだ無ければ 0
        double gpu_frame_time_ms() const noexcept;

        // ドライバーが裏で行うシェーダーの最適化を、続けさせるかドライバーに任せるか。今の最適化の進みを返す。
        // 同じシェーダーでも最適化の前後で時間が変わるので、測るときは always で毎フレーム呼び、finished になってから測る
        // (finished にならないこともあるので、待つ時間に上限を付ける)。測り終えたら automatic に戻す。どのスレッドから呼んでもよい
        driver_optimization_state set_driver_optimization( driver_optimization mode );

        // すべてのキューの完了を待つ
        void wait_idle();

        // GPU を使い続けられない(デバイスの喪失。TDR・ドライバの更新・GPU の取り外しなど。または毎フレームの
        // コマンドリスト・キュー・Present の呼び出しの失敗)。どのスレッドから呼んでもよい。
        // 戻らない(作り直しは無い)。失われた後の呼び出しは何もしないか失敗し、CPU は GPU を待たない。app::run() はこれで終わる
        bool lost() const noexcept;

        // D3D12 のデバイス(ID3D12Device*)。同じデバイスで計算する外部のライブラリなどに渡す。どのスレッドから呼んでもよい。
        // 参照カウントは増やさない。長く持つ側は AddRef() する。外部で作ったキューの完了は wait_idle() では待たないので、
        // 外部の作業を終えてから rhi::device を破棄する。デバッグレイヤーの設定(EnableDebugLayer() など)は変えない(デバイスが失われる)
        void* native_device() const noexcept;

        // 実装(engine/src/rhi の中だけ)
        impl& internal() noexcept { return *m_impl; }

    private:
        explicit device( std::unique_ptr<impl> device_impl );
        std::unique_ptr<impl> m_impl;
    };
}
