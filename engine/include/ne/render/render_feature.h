#pragma once

// render_feature: 描画の機能の単位(GBuffer、ライティング、SSAO、ポストエフェクトなど)。
// 組み込みの機能もユーザーの機能も、同じこのインターフェースで作る。
//
// - フレームをまたぐ状態(パイプライン、設定値など)を持つ。
// - 毎フレーム build() で、レンダーグラフにパスを追加する。他の機能とのリソースの受け渡しはブラックボードの
//   スロット(ne/render/slots.h)だけで行う。
// - 調整できる値は parameters() で並べる(ne/render/parameter.h)。
// - render_pipeline に「フェーズ」と「id」を付けて登録する。同じ id の機能を差し替えれば置き換えになる。

#include "ne/core/math.h"
#include "ne/core/result.h"
#include "ne/render/blackboard.h"
#include "ne/render/parameter.h"
#include "ne/render/render_graph.h"
#include "ne/render/shared_resources.h"
#include "ne/rhi/device.h"
#include "ne/rhi/unique_handle.h"

#include <array>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <initializer_list>
#include <optional>
#include <string_view>
#include <type_traits>
#include <vector>

namespace ne::job
{
    class scheduler;
}

namespace ne::render
{
    class gpu_scene;
    class indirect_renderer;

    // 挿入位置。build() はフェーズの順(同じフェーズの中は登録順)に呼ばれる
    enum class render_phase : u8
    {
        prepare,          // シーンのデータの転送など(最初に動く)
        opaque,           // 不透明な物を描く(GBuffer か forward)
        after_opaque,     // 影・SSAO など(不透明な物の後)
        lighting,
        after_lighting,
        transparent,
        post_process,
        output,           // トーンマッピング、scene_color → final_output の出力変換
        after_output,     // UI など(出力の変換の後)
        compose,          // HDR10 のとき: シーンと UI を合わせて final_output に符号化する(SDR では何もしない)
    };
    inline constexpr u32 render_phase_count = 10;

    std::string_view to_string( render_phase phase ) noexcept;
    std::optional<render_phase> parse_render_phase( std::string_view text ) noexcept;

    // フェーズの集合(機能の種類が置けるフェーズ。feature_type::phases)
    class render_phase_set
    {
    public:
        constexpr render_phase_set() noexcept = default;   // 空の組を作る(フェーズを含まない)
        constexpr render_phase_set( std::initializer_list<render_phase> phases ) noexcept
        {
            for( const render_phase phase : phases )
            {
                m_bits = static_cast<u16>( m_bits | bit( phase ) );
            }
        }
        static constexpr render_phase_set all() noexcept
        {
            render_phase_set set;
            set.m_bits = static_cast<u16>( ( 1u << render_phase_count ) - 1u );
            return set;
        }

        constexpr bool contains( render_phase phase ) const noexcept { return ( m_bits & bit( phase ) ) != 0; }
        constexpr bool empty() const noexcept { return m_bits == 0; }
        constexpr u16 bits() const noexcept { return m_bits; }
        friend constexpr bool operator==( const render_phase_set&, const render_phase_set& ) noexcept = default;

    private:
        static constexpr u16 bit( render_phase phase ) noexcept { return static_cast<u16>( 1u << static_cast<u32>( phase ) ); }
        u16 m_bits = 0;
    };

    // カメラ。射影は ne::math::perspective_reversed_z(reversed-Z、遠方無限)を前提にする
    // projection / view_projection はジッター(サブピクセルのずらし)を含む。ラスタライズとその深度から位置を戻す処理に使う。
    // ジッターを含まない行列(unjittered_*)は、モーションベクトル、履歴の読み戻し、シャドウのカスケードなど、
    // フレームごとに揺れてほしくない処理に使う
    struct render_camera
    {
        glm::mat4 view = glm::mat4( 1.0f );
        glm::mat4 projection = glm::mat4( 1.0f );
        glm::mat4 view_projection = glm::mat4( 1.0f );
        glm::mat4 unjittered_projection = glm::mat4( 1.0f );
        glm::mat4 unjittered_view_projection = glm::mat4( 1.0f );
        glm::vec3 position = glm::vec3( 0.0f );
        glm::vec2 jitter = glm::vec2( 0.0f );   // ジッター(ピクセル単位。右・下が正。-0.5〜0.5)

        // view と projection から残りを求める(ジッターなし)
        static render_camera from( const glm::mat4& view_matrix, const glm::mat4& projection_matrix ) noexcept;

        // 画面を pixels だけずらす(width × height の出力のピクセル単位)。projection と view_projection だけが変わる
        void set_jitter( const glm::vec2& pixels, u32 width, u32 height ) noexcept;

        glm::vec3 forward() const noexcept;   // 視線の向き(ワールド空間。ビュー空間の -Z)
        float near_plane() const noexcept;    // 近い面の距離(射影の z = near。距離 = near ÷ 深度)
        float vertical_fov() const noexcept;  // 縦の画角(ラジアン。射影の行列から求める)
    };

    // 平行光源と、一定の環境光(既定のライティングが使う)
    struct directional_light
    {
        glm::vec3 direction = glm::normalize( glm::vec3( -0.4f, -1.0f, -0.6f ) );   // 光が進む向き(ワールド空間)
        glm::vec3 illuminance = glm::vec3( 8.0f );                                  // 照度(線形 RGB)
        glm::vec3 sky_ambient = glm::vec3( 0.30f, 0.34f, 0.40f );                   // 上(空)からの環境光(放射輝度、線形 RGB)
        glm::vec3 ground_ambient = glm::vec3( 0.10f, 0.09f, 0.08f );                // 下(地面)からの環境光(放射輝度、線形 RGB)
    };

    // 出力の形式(renderer::render() がスワップチェーンから決める)
    enum class output_mode : u8
    {
        sdr,     // sRGB。トーンマッピングの後は 0〜1。UI は final_output に重ねる
        hdr10,   // PQ、Rec.2020(R10G10B10A2)。トーンマッピングの後は「1 = 紙の白」で peak / paper_white まで。
                 // UI は ui_overlay に描き、compose のフェーズで合わせる
    };

    // HDR10 で出すときの明るさ(nit)。0 ならモニターの値(renderer::render() が埋める)。SDR では使わない
    struct output_settings
    {
        float paper_white = 0.0f;   // シーンの白(トーンマッピングの 1)。0 なら Windows の「SDR コンテンツの明るさ」
        float ui_white = 0.0f;      // UI の白(UI の色 #fff)。0 なら paper_white と同じ
        float peak = 0.0f;          // 一番明るい所。0 ならモニターの最大(分からなければ 1000)

        // renderer::render() が決める
        output_mode mode = output_mode::sdr;
    };

    // LOD の選び方(GPU のカリングがインスタンスごとに LOD を選ぶ。ne/render/indirect_renderer.h の lod_selection)
    struct lod_settings
    {
        float pixel_error = 1.0f;   // 画面上で許す形の差(物理ピクセル)。大きいほど粗い LOD を使う
        i32 forced = -1;            // 0 以上ならすべてこの LOD に固定する(デバッグ。LOD の数 - 1 で抑える)
        u32 shadow_offset = 1;      // 影のパスは、メインのカメラで選んだ LOD にこれを足す(影は粗くてよい)
        float fade_time = 0.25f;    // LOD を切り替えるとき、この秒数だけ前の LOD とディザで混ぜる(0 ならすぐ切り替える。影は混ぜない)
        // 選んだ LOD とフェードの進み具合を常駐描画シーンに残す。同じシーンを複数のビューで描くときは、1 つのビュー以外を false にする
        // (残すのは 1 組だけなので。false のビューは自分のカメラで LOD を選び、フェードしない)
        bool keep_state = true;
    };

    namespace detail
    {
        // 型ごとの鍵(inline 関数の static はプログラムで1つ)。view_parameters と view_outputs が使う
        template<class T>
        const void* view_type_key() noexcept
        {
            static const char k = 0;
            return &k;
        }
    }

    // 機能ごとのパラメータ(型で引く)。機能はパラメータの型をヘッダーに置き、build() で view.parameters.get<型>() で読む
    // (入れていなければ既定の値)。ビューを作る側が set() で入れる。機能を足しても render_view の型は変わらない
    //   view.parameters.set( render::lod_settings{ .pixel_error = 2.0f } );
    //   const render::lod_settings& lod = view.parameters.get<render::lod_settings>();
    class view_parameters
    {
    public:
        template<class T>
        void set( T value )
        {
            share( std::make_shared<const T>( std::move( value ) ) );
        }
        // 作ってある値をコピーせずに入れる(毎フレーム同じ大きな値を渡す側。変わったときだけ作り直す)
        template<class T>
        void share( std::shared_ptr<const T> value )
        {
            for( entry& e : m_entries )
            {
                if( e.key == key<T>() )
                {
                    e.value = std::move( value );
                    return;
                }
            }
            m_entries.push_back( { key<T>(), std::move( value ) } );
        }

        template<class T>
        const T* find() const noexcept
        {
            for( const entry& e : m_entries )
            {
                if( e.key == key<T>() )
                {
                    return static_cast<const T*>( e.value.get() );
                }
            }
            return nullptr;
        }

        template<class T>
        const T& get() const noexcept
        {
            if( const T* p = find<T>() )
            {
                return *p;
            }
            static const T fallback{};
            return fallback;
        }

        std::size_t size() const noexcept { return m_entries.size(); }

    private:
        struct entry
        {
            const void* key = nullptr;
            std::shared_ptr<const void> value;   // コピーしたビューどうしで共有する(書き換えない。set() は置き換える)
        };

        template<class T>
        static const void* key() noexcept
        {
            return detail::view_type_key<T>();
        }

        std::vector<entry> m_entries;
    };

    // ビューの parameters に入れるマーク: 1 枚だけ描くビュー(環境マップの撮影など)。時間方向にためる機能(ne.taa)は
    // ジッターも履歴も使わず、temporal_accumulation も立てない(ほかの機能はためない前提の品質で描く)
    struct still_view
    {
    };

    // 機能が出す結果(型で引く。view_parameters の出力の側)。ビューを描く側が renderer::render() に渡し、描いた後に読む。
    // 機能は結果の型をヘッダーに置き、publish() で outputs.get<型>() に書き足す。読んだ側が clear() する
    //   renderer.render( target, pipeline, view, &outputs );
    //   if( render::pick_hits* hits = outputs.find<render::pick_hits>() ) { ... }
    //   outputs.clear();
    class view_outputs
    {
    public:
        // T の結果(無ければ既定の値で作る)
        template<class T>
        T& get()
        {
            if( T* p = find<T>() )
            {
                return *p;
            }
            m_entries.push_back( { detail::view_type_key<T>(), value_ptr( new T{}, []( void* p ) { delete static_cast<T*>( p ); } ) } );
            return *static_cast<T*>( m_entries.back().value.get() );
        }

        template<class T>
        T* find() noexcept
        {
            return find_in<T>( *this );
        }

        template<class T>
        const T* find() const noexcept
        {
            return find_in<T>( *this );
        }

        void clear() noexcept { m_entries.clear(); }
        bool empty() const noexcept { return m_entries.empty(); }

    private:
        using value_ptr = std::unique_ptr<void, void ( * )( void* )>;
        struct entry
        {
            const void* key = nullptr;
            value_ptr value;
        };

        // const と非 const の find() の中身(Self の const をそのまま返す型に移す)
        template<class T, class Self>
        static auto find_in( Self& self ) noexcept -> std::conditional_t<std::is_const_v<Self>, const T*, T*>
        {
            for( const entry& e : self.m_entries )
            {
                if( e.key == detail::view_type_key<T>() )
                {
                    return static_cast<T*>( e.value.get() );
                }
            }
            return nullptr;
        }

        std::vector<entry> m_entries;
    };

    // 描くシーン(常駐描画シーンと、GPU 駆動描画)。render_view::parameters に入れる。入れなければ、シーンを描く機能
    // (ne.scene_upload、ne.gbuffer、ne.directional_shadows)は何もしない
    struct scene_source
    {
        gpu_scene* scene = nullptr;              // 描く常駐描画シーン
        indirect_renderer* indirect = nullptr;   // GPU 駆動描画(カリングと間接描画)。無ければ影とカリングなし
        u32 lod_slot = 0;                        // LOD の状態の枠(ビューごと。gpu_scene::lod_slot_for())
        // 変形(スキニングとブレンドシェイプ)をこのビューで計算する。1 フレームに複数のビューを描くときは最初のビューだけ true にし、
        // 後のビューはその結果を読む(app::run() の描画ループが決める)
        bool deform = true;
    };

    // 1 つのビューを描くのに必要なもの(フレームごとのスナップショット)。どの機能も使う共通のものだけを持ち、
    // 機能ごとのもの(シーン・UI・LOD・HDR の明るさなど)は parameters に入れる
    struct render_view
    {
        render_camera camera;
        directional_light light;
        std::array<float, 4> background = { 0.0016f, 0.0021f, 0.0032f, 1.0f };   // 何も描かれていない所の色(線形 RGBA)
        float time = 0.0f;         // シーンの時刻(秒。時間で動く表現に使う)
        float delta_time = 0.0f;   // 前のフレームからの時間(秒。自動露出の順応などに使う)

        // 機能ごとのパラメータ: scene_source(描くシーン)、output_settings(HDR10 の明るさ。mode と 0 の値は
        // renderer::render() が決めて入れ直す)、lod_settings(LOD の選び方)、
        // ui::ui_overlay・ui::world_ui_panels(ne.ui。ne/ui/render_feature.h)など
        view_parameters parameters;

        // renderer::render() が設定する
        u32 width = 0;                                       // 出力先の大きさ
        u32 height = 0;
        render_camera previous_camera;                       // 前のフレームのカメラ(最初と reset_history() の後は camera と同じ)
        bool history_reset = false;                          // 最初のフレームと reset_history() の後: 前のフレームの結果を使わない
        u64 frame_index = 0;                                 // このビューで描いたフレームの数(初めは 0)
        // prepare_view() で機能が設定する
        bool temporal_accumulation = false;   // 前のフレームと混ぜる機能(TAA)がある。ノイズをフレームごとに変えてよい
    };

    // 頂点シェーダーとピクセルシェーダーの組。パイプラインを作り直す機能(出力の形式ごと、深度バイアスの変更など)が持ち続ける
    struct graphics_shaders
    {
        std::vector<std::byte> vertex;
        std::vector<std::byte> pixel;   // ピクセルシェーダー(DXIL。空なら深度だけを書く)

        // desc のシェーダーをこの組にしてパイプラインを作る(desc にはシェーダー以外を書く)
        result<rhi::unique_pipeline> create_pipeline( rhi::device& device, rhi::graphics_pipeline_desc desc ) const;
    };

    // 機能を作るときに渡すもの
    struct feature_context
    {
        rhi::device& device;
        std::filesystem::path shader_directory;   // コンパイル済みのシェーダーのフォルダ(普通は <実行ファイルのフォルダ>/shaders)
        job::scheduler* jobs = nullptr;           // 重い CPU の処理を裏で進めるとき(無ければ機能がその場で処理する)
        // 機能どうしで共有するリソースの置き場。同じものを渡したパイプラインの機能が 1 つを使う
        // (runtime は 1 つを全部のパイプラインに渡す。省くとこの context とそのコピーの間だけで共有する)
        std::shared_ptr<shared_resources> shared = std::make_shared<shared_resources>();

        // <shader_directory>/<name>.cso を読む(name の例: "ne.lighting.cs")
        result<std::vector<std::byte>> load_shader( std::string_view name ) const;

        // 頂点シェーダーとピクセルシェーダーを読む。pixel を省くと頂点シェーダーだけ
        result<graphics_shaders> load_graphics_shaders( std::string_view vertex, std::string_view pixel = {} ) const;

        // compute シェーダー1つのパイプライン。デバッグ名はシェーダーの名前
        result<rhi::unique_pipeline> create_compute_pipeline( std::string_view shader_name ) const;

        // グラフィックスのパイプライン。シェーダーは名前で指定し、desc にはそれ以外を書く
        //     context.create_graphics_pipeline( "ne.gbuffer.vs", "ne.gbuffer.ps", { .render_target_formats = { ... }, ... } )
        result<rhi::unique_pipeline> create_graphics_pipeline( std::string_view vertex, std::string_view pixel,
                                                               const rhi::graphics_pipeline_desc& desc ) const;

        // スペキュラの環境光の BRDF の表(shared の 1 つを使う。最初に要ったときに読む)
        result<shared_texture> brdf_lut() const { return shared->brdf_lut( device, shader_directory ); }
    };

    class render_feature
    {
    public:
        virtual ~render_feature() = default;

        // 毎フレーム、すべての機能の build() の前に呼ばれる。ビューを変えてよい(TAA がカメラにジッターを入れるなど)。
        // 変えたビューが、すべての機能の build() に渡る
        virtual void prepare_view( render_view& ) {}

        // 毎フレーム呼ばれる。グラフにパスを追加し、ブラックボードのスロットを読み書きする。
        // device::begin_frame() の後に呼ばれる(このフレーム番号を前に使ったフレームの GPU は終わっている)ので、
        // フレームごとに持つ upload ヒープの領域(frame_number() % frames_in_flight)にここで書いてよい
        virtual void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) = 0;

        // デプスプリパス: opaque のフェーズの機能だけ、毎フレーム、opaque のどの機能の build() よりも前に(登録順に)呼ばれる。
        // 深度だけを scene_depth に描き足す(ne.gbuffer が作る)。build() では、深度が等しいピクセルだけを GBuffer に描く
        // (先に描く物も後に描く物も、隠れたピクセルをシェーディングしない)。プリパスを持たない機能は build() で深度も書く
        virtual void build_depth( render_graph&, rg_blackboard&, const render_view& ) {}

        // すべての機能の build() の後に呼ばれる(renderer::render() に view_outputs を渡したときだけ)。結果を outputs に書き足す
        virtual void publish( view_outputs& ) {}

        // フレームの終わりに 1 回呼ばれる(どのビューを描いたかによらない。app::render_result::frame_outputs)。
        // 頼んだビューより後のフレームに終わる仕事(読み戻しなど)の結果を書き足す
        virtual void publish_frame( view_outputs& ) {}

        // 終わっていない仕事(読み戻しなど)がある。描くものが無くても、描画スレッドはフレームを回す(publish_frame() に届くまで)
        virtual bool waiting() const { return false; }

        // 調整できる値を並べる(既定では無し)。書き換えた値は次の build() から使われる
        virtual void parameters( parameter_list& ) {}

        // render_pipeline::set_parameter() で値を書き換えた後に呼ばれる(作るときの定義の値も)。値から作るもの(見本の数ごとの
        // パイプラインなど)はここで作り直す。build() は描くだけにする(描画スレッド。前のフレームの GPU が使っている
        // パイプラインを放してよい: rhi が GPU の終わりまで待って消す)
        virtual void parameters_changed() {}

    protected:
        render_feature() = default;
        render_feature( const render_feature& ) = delete;
        render_feature& operator=( const render_feature& ) = delete;
    };
}
