#pragma once

// レンダーグラフ。1 フレームの描画を「パス」と「リソース」の宣言として組み立て、
// 不要なパスの除去、一時リソースの確保、バリアの挿入、レンダーパスの開始と終了を自動で行う。
//
// 使い方(毎フレーム):
//     graph.reset();
//     rg_texture color = ...;
//     struct pass_data { rg_texture color; };
//     graph.add_pass<pass_data>( "forward", queue_type::graphics,
//         [ & ]( rg_builder& builder, pass_data& data ) {            // 宣言(その場で呼ばれる)
//             data.color = builder.create_texture( "scene_color", { width, height, rhi::format::r16g16b16a16_float } );
//             builder.color_target( data.color, rhi::load_op::clear );
//             builder.depth_target( depth, { .load = rhi::load_op::clear } );
//         },
//         [ = ]( const pass_data& data, rg_context& context ) {     // 記録(execute() のときに呼ばれる)
//             context.commands().set_pipeline( pipeline );
//             ...
//         } );
//     if( graph.compile() ) graph.execute( commands );
//
// ルール:
// - setup はその場で1回呼ばれる。execute のラムダと pass_data はフレームのアリーナに置かれ、reset() で破棄される。
//   execute のラムダは、スタック上の変数を参照でキャプチャしてはならない(値か、フレームより長生きするものへのポインタ)。
// - 一時リソース(create_texture / create_buffer)の最初のアクセスは書き込みにする(内容は未定義のため)。
//   色・深度のターゲットなら load_op::clear か discard にする。
// - 1 つのパスの中で、同じリソースに書き込みと別の種類のアクセスを混ぜない。
// - 書き込んだものがインポートしたリソースでも、残るパスが読むリソースでもないパスは除去される
//   (side_effect() で除去を止められる)。
//
// 実装の範囲:
// - パスは宣言の順に記録する(並べ替えない)。async_compute のパスは compute キューに記録し、キューをまたぐ依存が
//   あるところだけ送信して GPU 上で待つ。その間に graphics キューが進められるパスが無ければ、async_compute のパスも
//   graphics キューで動かす(並ばないのに、キューの受け渡しの時間だけがかかるため)。
// - 一時リソースはプールから確保し、寿命が重ならないものは実体を使い回すか、同じ GPU メモリに重ねて置く
//   (エイリアシング)。
// - バリアは従来の ResourceBarrier。同じキューで連続する読み取りはまとめて1回の遷移にする。
// - パスごとの GPU 時間を計る(pass_timings())。

#include "ne/core/frame_arena.h"
#include "ne/core/result.h"
#include "ne/interop/view.h"
#include "ne/rhi/command_context.h"
#include "ne/rhi/device.h"
#include "ne/rhi/swap_chain.h"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace ne::render
{
    class render_graph;

    // パスを動かすキュー
    enum class queue_type : u8
    {
        graphics,        // graphics キューで順に動かす(描画も compute のディスパッチもできる)
        async_compute,   // compute キューで、graphics キューのパスと並んで動かす(描画のターゲットは使えない)。
                         // 並んで進められる graphics のパスが無いときと、set_async_compute( false ) のときは、
                         // graphics キューで順に動かす
    };

    // パスがリソースをどう使うか
    enum class rg_access : u8
    {
        // 読み取り
        shader_read,         // SRV(全シェーダーステージ)
        indirect_argument,
        index_buffer,
        copy_source,
        depth_read,          // 深度のターゲットとして読むだけ(depth_read の状態)
        acceleration_structure_read,    // 加速構造をレイで読む(RayQuery)か、TLAS の作成で BLAS として読む
        resolve_source,      // MSAA のテクスチャを resolve() で読む(テクスチャだけ)
        // 書き込み
        render_target,
        depth_write,
        unordered_access,    // UAV として読み書きする
        copy_dest,
        acceleration_structure_build,   // 加速構造を作る(build_blas / build_tlas の書き先)
        resolve_dest,        // resolve() の書き先(見本の数 1 のテクスチャだけ)
    };

    constexpr bool is_write( rg_access access ) noexcept { return access >= rg_access::render_target; }

    struct rg_texture
    {
        static constexpr u32 invalid = 0xFFFFFFFFu;
        u32 index = invalid;
        explicit operator bool() const noexcept { return index != invalid; }
        friend bool operator==( rg_texture, rg_texture ) noexcept = default;
    };

    struct rg_buffer
    {
        static constexpr u32 invalid = 0xFFFFFFFFu;
        u32 index = invalid;
        explicit operator bool() const noexcept { return index != invalid; }
        friend bool operator==( rg_buffer, rg_buffer ) noexcept = default;
    };

    // 加速構造(取り込むだけ。実体は所有者が持ち続ける)。状態の遷移は無く、作った後に読む・作り直すときに UAV バリアを入れる
    struct rg_acceleration_structure
    {
        static constexpr u32 invalid = 0xFFFFFFFFu;
        u32 index = invalid;
        explicit operator bool() const noexcept { return index != invalid; }
        friend bool operator==( rg_acceleration_structure, rg_acceleration_structure ) noexcept = default;
    };

    struct rg_texture_desc
    {
        u32 width = 0;
        u32 height = 0;
        rhi::format format = rhi::format::unknown;
        std::array<float, 4> clear_color = { 0.0f, 0.0f, 0.0f, 0.0f };   // 消す色(レンダーターゲットのクリアを速くする値)
        float clear_depth = 0.0f;
        u32 array_size = 1;   // 配列の要素の数(2 以上でテクスチャ配列。深度だけ)
        u32 mip_levels = 1;   // 2 以上は mip 付き(UAV で書く色のテクスチャのみ。パスは全 mip をまとめて読み書きする)
        // 1 ピクセルの見本の数(MSAA。1 / 2 / 4 / 8)。2 以上は描く先(color_target / depth_target)・resolve_source・shader_read に使える
        // (UAV やコピーには使えない)。平均でよければ add_resolve_pass()(resolve_source と見本の数 1 の resolve_dest)、
        // 見本ごとに読むなら shader_read して、シェーダーで Texture2DMS g_ms_textures[ rg_context::bindless() ] を Load する
        u32 sample_count = 1;
    };

    // 色のターゲットの使い方(rg_builder::color_target())
    struct rg_color_target
    {
        rhi::load_op load = rhi::load_op::load;
        std::array<float, 4> clear_color = { 0.0f, 0.0f, 0.0f, 0.0f };
        bool raw_view = false;   // sRGB の変換をしないビューで書く(バックバッファのみ。rhi::color_attachment::raw_view)
    };

    // 深度のターゲットの使い方(rg_builder::depth_target())
    struct rg_depth_target
    {
        rhi::load_op load = rhi::load_op::load;
        float clear_depth = 0.0f;   // 深度を消す値(reversed-Z なので、遠くを表す 0 が普通)
        bool read_only = false;     // depth_read にする(同じパスで SRV として読むこともできる。load_op::load のみ)
        u32 array_slice = 0;        // テクスチャ配列なら、描くスライス(load_op もそのスライスだけ)
    };

    struct rg_buffer_desc
    {
        u64 size = 0;   // バッファの大きさ(バイト。4 の倍数)
    };

    // 一時リソースの実体のプール。フレームをまたいで使い回し、しばらく使われなかったものは解放する。
    // render_graph より長く生かす
    class rg_resource_pool final : non_copyable
    {
    public:
        explicit rg_resource_pool( rhi::device& device );
        ~rg_resource_pool();

        void set_max_idle_frames( u32 frames ) noexcept;
        u32 texture_count() const noexcept;

    private:
        friend class render_graph;
        struct impl;   // engine/src/render/render_graph_impl.h
        std::unique_ptr<impl> m_impl;
    };

    // execute のラムダに渡すもの
    class rg_context final : non_copyable
    {
    public:
        rhi::command_context& commands() noexcept { return m_commands; }
        rhi::device& device() noexcept { return m_device; }

        const rg_texture_desc& desc( rg_texture graph_texture ) const;
        const rg_buffer_desc& desc( rg_buffer graph_buffer ) const;

        // 実体(バックバッファは無効なハンドル)
        rhi::texture_handle texture( rg_texture graph_texture ) const noexcept;
        rhi::buffer_handle buffer( rg_buffer graph_buffer ) const noexcept;
        rhi::acceleration_structure_handle acceleration_structure( rg_acceleration_structure structure ) const noexcept;

        // バインドレス番号(Texture2D g_textures[] / ByteAddressBuffer g_buffers[] /
        // RaytracingAccelerationStructure g_acceleration_structures[]。加速構造は TLAS だけ)。
        // バックバッファも読める(sRGB の変換をしないので、sRGB の値がそのまま読める)
        u32 bindless( rg_texture graph_texture ) const noexcept;
        u32 bindless( rg_buffer graph_buffer ) const noexcept;
        u32 bindless( rg_acceleration_structure structure ) const noexcept;

        // set_unordered_access() に渡す形
        rhi::unordered_access_view uav( rg_texture graph_texture, u32 mip = 0 ) const noexcept;
        rhi::unordered_access_view uav( rg_buffer graph_buffer ) const noexcept;

    private:
        friend class render_graph;
        rg_context( const render_graph& graph, rhi::command_context& context, rhi::device& rhi_device )
            : m_graph( graph ), m_commands( context ), m_device( rhi_device )
        {
        }
        const render_graph& m_graph;
        rhi::command_context& m_commands;
        rhi::device& m_device;
    };

    // setup のラムダに渡すもの。このパスが使うリソースを宣言する
    class rg_builder final : non_copyable
    {
    public:
        rg_texture create_texture( std::string_view name, const rg_texture_desc& texture_desc );
        rg_buffer create_buffer( std::string_view name, const rg_buffer_desc& buffer_desc );

        rg_texture read( rg_texture texture, rg_access access = rg_access::shader_read );
        rg_texture write( rg_texture texture, rg_access access = rg_access::unordered_access );
        rg_buffer read( rg_buffer buffer, rg_access access = rg_access::shader_read );
        rg_buffer write( rg_buffer buffer, rg_access access = rg_access::unordered_access );
        // 加速構造: read は acceleration_structure_read、write は acceleration_structure_build。
        // 作る入力(頂点・インデックス・インスタンスの並び)はバッファの shader_read、作業用は unordered_access
        rg_acceleration_structure read( rg_acceleration_structure structure );
        rg_acceleration_structure write( rg_acceleration_structure structure );

        // 色のターゲット(呼んだ順に SV_Target0, 1, ...)。render_target への書き込みとして扱う
        void color_target( rg_texture texture, rhi::load_op load = rhi::load_op::load,
                           const std::array<float, 4>& clear_color = { 0.0f, 0.0f, 0.0f, 0.0f } );
        void color_target( rg_texture texture, const rg_color_target& target );

        // 深度のターゲット(rg_depth_target で読み込み方、読み取り専用、テクスチャ配列のスライスを指定する)
        void depth_target( rg_texture texture, const rg_depth_target& target = {} );

        // 出力が使われなくても除去しない
        void side_effect() noexcept;

        const rg_texture_desc& desc( rg_texture texture ) const;
        const rg_buffer_desc& desc( rg_buffer buffer ) const;

    private:
        friend class render_graph;
        rg_builder( render_graph& graph, u32 pass ) : m_graph( graph ), m_pass( pass ) {}
        render_graph& m_graph;
        u32 m_pass;
    };

    struct rg_statistics
    {
        u32 passes = 0;
        u32 culled_passes = 0;
        u32 transient_textures = 0;
        u32 transient_buffers = 0;
        u32 barriers = 0;
        u32 queue_waits = 0;   // キューの間の待ちの数
        u32 async_passes = 0;  // compute キューで動かしたパスの数
        u32 aliasing_barriers = 0;
        u64 aliased_memory = 0;     // エイリアシングで重ねて置いた一時リソースのメモリ(バイト)
        u64 unaliased_memory = 0;   // 同じリソースを、エイリアシングせずに置いた場合のメモリ(バイト)
        bool reused_plan = false;   // compile() が前のフレームの結果を使い回した(set_plan_cache())
    };

    // フレームをまたいで中身を残すテクスチャ(render_graph::history_texture())。2 枚を交互に使う
    struct rg_texture_history
    {
        rg_texture previous;   // 前のフレームに current として書いたもの(読むだけ)
        rg_texture current;    // このフレームに書くもの(次のフレームの previous)
        bool valid = false;    // previous に前のフレームの中身がある
    };

    // フレームをまたいで中身を残すテクスチャ1枚(render_graph::persistent_texture())。一部だけを書き直して使い続ける
    struct rg_persistent_texture
    {
        rg_texture texture;
        bool valid = false;   // 前のフレームまでの中身がある(false なら中身は未定義)
        u64 writes = 0;       // 中身が残ったフレームの数(書いたパスが実際に動くと 1 増える。書いたはずのフレームが
                              // compile の失敗などで捨てられたことを、次のフレームに見分ける)
    };

    // persistent_texture() の中身を、自分が書いたものとして持ち続けているか(フレームをまたいで使い回す表・影のマップ)。
    // 書くパスを足したフレームに wrote() を呼ぶ。holds() は、そのパスが実際に動き(writes が 1 増えた)、その後に作り直し・
    // invalidate_history() で捨てられていなければ true(compile() の失敗などで書くはずのフレームが失われたら false)
    class rg_persistent_content
    {
    public:
        bool holds( const rg_persistent_texture& texture ) const noexcept { return m_wrote && texture.valid && texture.writes == m_writes; }
        void wrote( const rg_persistent_texture& texture ) noexcept
        {
            m_wrote = true;
            m_writes = texture.writes + 1;
        }

    private:
        u64 m_writes = 0;
        bool m_wrote = false;
    };

    // フレームをまたいで中身を残すバッファ(render_graph::persistent_buffer())。1 つを読み書きし続ける
    struct rg_persistent_buffer
    {
        rg_buffer buffer;
        bool valid = false;    // 前のフレームの中身がある(false なら中身は未定義)
    };

    // パスの GPU 時間(render_graph::pass_timings())
    struct rg_pass_timing
    {
        std::string name;           // パスの名前
        std::string scope;          // パスを足した機能の id
        queue_type queue = queue_type::graphics;   // パスが実際に動いたキュー
        float milliseconds = 0.0f;  // パスの GPU 時間(ミリ秒。パスの前のバリアを含む)
        // GPU 上で動き始めた時刻(ミリ秒。このグラフの最初に動いたパスが 0)。キューをまたいで比べられる(compute の並走が分かる)
        float start_ms = 0.0f;
    };

    // 1 フレームのトータルの GPU 時間(最初のパスの始まりから最後のパスの終わりまで。ミリ秒。空なら 0)
    float frame_span_ms( std::span<const rg_pass_timing> timings ) noexcept;
    // いくつかのフレームの時間から、トータルの時間が中央値のフレームの番号(偶数なら小さい方の真ん中。空なら 0)
    std::size_t median_frame( std::span<const std::vector<rg_pass_timing>> frames );

    // 組み上がったグラフの説明(render_graph::describe()。エディタがパスとリソースの表を出す)
    struct rg_resource_info
    {
        std::string name;
        bool imported = false;   // 外から取り込んだもの(フレームをまたぐもの・バックバッファなど)
        bool texture = true;     // テクスチャ(false ならバッファか加速構造)
    };

    struct rg_pass_info
    {
        std::string name;
        std::string scope;       // パスを足した機能の id
        queue_type queue = queue_type::graphics;   // パスが実際に動くキュー(compile() の後に決まる)
        bool culled = false;     // 出力が使われないので除いた
        std::vector<u32> reads;  // rg_description::resources の番号(重ねない)
        std::vector<u32> writes;
    };

    struct rg_description
    {
        std::vector<rg_pass_info> passes;   // パス(足した順)
        std::vector<rg_resource_info> resources;
    };

    class render_graph final : non_copyable
    {
    public:
        render_graph( rhi::device& rhi_device, rg_resource_pool& pool );
        ~render_graph();

        // 新しいフレームのグラフを始める(前のフレームの宣言とアリーナを捨てる)
        void reset();

        // 外部のリソースを取り込む。current は今の状態、final_state は execute() の最後に戻す状態。
        // 同じ実体を2回取り込むと、同じハンドルを返す
        rg_texture import_texture( std::string_view debug_name, rhi::texture_handle texture, rhi::resource_state current,
                                   rhi::resource_state final_state );
        // バッファは各フレームの先頭で common に戻るので、通常は current = common
        rg_buffer import_buffer( std::string_view debug_name, rhi::buffer_handle buffer,
                                 rhi::resource_state current = rhi::resource_state::common );
        // スワップチェーンの現在のバックバッファ(最後に present の状態に戻す)
        rg_texture import_back_buffer( std::string_view debug_name, rhi::swap_chain& target );
        // texture がバックバッファ(sRGB の変換をしないビュー rg_color_target::raw_view が使える)
        bool is_back_buffer( rg_texture texture ) const noexcept;
        // 加速構造(ずっと RAYTRACING_ACCELERATION_STRUCTURE の状態なので、状態は渡さない)
        rg_acceleration_structure import_acceleration_structure( std::string_view debug_name, rhi::acceleration_structure_handle structure );

        // フレームをまたいで中身を残すリソース。実体はプールが持ち、鍵は「今のスコープ(機能の id)+ name」。
        // GPU の上の状態はグラフが覚える(テクスチャはフレームの終わりに shader_resource、バッファは common に戻る)。
        // valid が false になるのは: 初めて使うとき、desc・usage が変わって作り直したとき、invalidate_history() のフレーム。
        // execute() で書き込みのパスが動いたフレームだけ中身が残る(compile() に失敗したフレームや、書くパスが
        // 除去されたフレームは、前の状態のまま)。max_idle_frames のあいだ使われなかったものは捨てる。
        // 前の中身を残すので、エイリアシングの対象にはならない。1 フレームに同じ名前で2回は呼べない。
        // 同じグラフで1フレームに2つのビューを描くと、同じ実体を使ってしまう(ビューごとには分けない)
        rg_texture_history history_texture( std::string_view debug_name, const rg_texture_desc& texture_desc,
                                            rhi::texture_usage usage = rhi::texture_usage::shader_resource |
                                                                       rhi::texture_usage::unordered_access );
        // 1 枚を読み書きし続ける(書かなかった部分は前の中身のまま)。usage は描く先(depth_stencil など)も選べる
        rg_persistent_texture persistent_texture( std::string_view debug_name, const rg_texture_desc& texture_desc,
                                                  rhi::texture_usage usage = rhi::texture_usage::shader_resource |
                                                                             rhi::texture_usage::unordered_access );
        // usage は shader_resource | unordered_access
        rg_persistent_buffer persistent_buffer( std::string_view debug_name, const rg_buffer_desc& buffer_desc );
        // このフレームは前の中身を使わない(valid を false にする。renderer がカメラを切り替えたとき = view.history_reset に呼ぶ)
        void invalidate_history() noexcept;

        template <class Data, class Setup, class Execute>
        const Data& add_pass( std::string_view debug_name, queue_type queue, Setup&& setup, Execute&& execute_fn );

        // MSAA のテクスチャ source の見本を平均して、見本の数 1 の新しいテクスチャ(一時テクスチャの名前 name、パスの名前も name)に
        // 書くパス(graphics キュー)を足し、そのテクスチャを返す。大きさと形式は source と同じ
        rg_texture add_resolve_pass( std::string_view debug_name, rg_texture source );

        // 返す参照はリソースを追加(取り込み・作成)すると無効になるので、続けて使うときは値で受ける
        const rg_texture_desc& desc( rg_texture texture ) const;
        const rg_buffer_desc& desc( rg_buffer buffer ) const;
        std::string_view name( rg_texture texture ) const;

        // エラーメッセージの先頭に付ける名前(レンダーパイプラインが機能の id を設定する)
        void set_scope( std::string_view scope_name );
        std::string_view scope() const noexcept;

        // 宣言の誤りを記録する(compile() が失敗する)
        void error( std::string_view message );

        // 不要なパスの除去、検証、一時リソースの確保、バリアの計画(宣言が前のフレームと同じなら、前の結果を使う)
        result<void> compile();

        // 記録する。compile() が成功した後に1回だけ呼ぶ。commands は graphics のコマンドリスト
        // (begin_frame() のもの)。非同期コンピュートのパスは device の compute キューに記録し、
        // キュー間の同期のために、フレームの途中で送信(device::submit)することがある
        void execute( rhi::command_context& commands );

        // このビューの共通の定数(b2。shader::view_constants)。execute() が graphics と compute のリストに 1 回ずつ置く
        // (renderer がビューごとに設定する。設定しなければ置かない)。reset() で消える
        void set_view_constants( const shader::view_constants& constants );

        // queue_type::async_compute のパスを、並んで進められるときに compute キューで動かすか(false なら、いつも
        // graphics キューで順に動かす)。
        // 次の compile() から反映する
        void set_async_compute( bool enabled ) noexcept;

        // 寿命が重ならない一時リソースを、同じ GPU メモリに重ねて置くか(メモリのエイリアシング)。
        // 対象は、1 つのキューだけで使い、初期化の要らない(レンダーターゲット・深度なら最初にクリアか discard する)もの
        void set_aliasing( bool enabled ) noexcept;

        // 宣言が前のフレームと同じとき、compile() の結果(パスの除去、状態の遷移、エイリアシングの格納先、一時リソースの
        // 実体)を使い回すか(既定は使い回す)。比べるのはパスの並びとキュー、アクセス、一時リソースの定義、グラフの設定。
        // プールの実体が増えたり捨てられたりしたフレームは作り直す。false にすると毎フレーム作り直す
        void set_plan_cache( bool enabled ) noexcept;

        // パスごとの GPU 時間を計るか(既定は計る)。次の execute() から反映する
        void set_pass_timing( bool enabled ) noexcept;

        // GPU の完了を待ち終えた最新のフレーム(rhi::frames_in_flight フレーム前)の、パスごとの GPU 時間。
        // 記録した順に並ぶ。キューの違うパスは並んで動くので、合計はフレームの時間と一致しない。execute() で更新される
        std::span<const rg_pass_timing> pass_timings() const noexcept;

        const rg_statistics& statistics() const noexcept;
        // 今のフレームのパスとリソース(次の reset() まで。キューと除いたかは compile() の後に決まる)
        rg_description describe() const;
        frame_arena& arena() noexcept;   // フレームの間だけ生きるメモリ(reset() で捨てる)
        // 「prefix + 番号」の名前(arena に書く。毎フレーム作るパス・リソースの名前を、ヒープを使わずに作る)
        std::string_view numbered_name( std::string_view prefix, u32 number );
        rhi::device& device() noexcept;

    private:
        friend class rg_builder;
        friend class rg_context;
        struct impl;   // engine/src/render/render_graph_impl.h

        // add_pass() の中身(テンプレートでない部分): パスを足し、setup の後で実行する関数を付ける
        using pass_function = void ( * )( void* execute_object, const void* data, rg_context& context );
        u32 begin_pass( std::string_view debug_name, queue_type queue );
        void end_pass( u32 pass, void* execute_object, const void* data, pass_function invoke );

        std::unique_ptr<impl> m_impl;
    };

    // --- テンプレートの実装 ---

    template <class Data, class Setup, class Execute>
    const Data& render_graph::add_pass( std::string_view debug_name, queue_type queue, Setup&& setup, Execute&& execute_fn )
    {
        static_assert( std::is_invocable_v<Setup&, rg_builder&, Data&> );
        using execute_type = std::decay_t<Execute>;
        static_assert( std::is_invocable_v<const execute_type&, const Data&, rg_context&> );

        const u32 pass = begin_pass( debug_name, queue );
        Data* data = arena().create<Data>();
        rg_builder builder( *this, pass );
        setup( builder, *data );

        end_pass( pass, arena().create<execute_type>( std::forward<Execute>( execute_fn ) ), data,
                  []( void* object, const void* pass_data, rg_context& context ) {
                      ( *static_cast<const execute_type*>( object ) )( *static_cast<const Data*>( pass_data ), context );
                  } );
        return *data;
    }
}
