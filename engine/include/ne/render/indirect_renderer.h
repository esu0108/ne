#pragma once

// 常駐描画シーンのインスタンスを GPU 駆動で描く(視錐台カリングと ExecuteIndirect)。

#include "ne/core/math.h"
#include "ne/core/result.h"
#include "ne/render/gpu_scene.h"
#include "ne/render/render_feature.h"
#include "ne/render/render_graph.h"
#include "ne/rhi/command_context.h"
#include "ne/rhi/device.h"
#include "ne/rhi/unique_handle.h"

#include "ne/interop/draw.h"

#include <array>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace ne::render
{
    // 描画用のルート定数は shader::draw_constants(ne/interop/draw.h)。

    // 描く組: 普通の組とフェード中の組(LOD の切り替え中。write のパスで fade_step > 0 のときだけある)それぞれの、
    // マテリアルの種類(ビット k が shader::material_class k。両面・アルファで抜く)。indirect_renderer::draw() が選ぶ
    struct indirect_draw_set
    {
        static constexpr u8 all_classes = static_cast<u8>( ( 1u << shader::material_class_count ) - 1u );
        static constexpr u8 class_bit( u32 material_class ) noexcept { return static_cast<u8>( 1u << material_class ); }

        u8 normal = all_classes;
        u8 fade = all_classes;
    };

    // 視錐台カリングの結果(1 つの視点・条件ごと)。レンダーグラフの一時バッファ
    struct indirect_draw_list
    {
        rg_buffer commands;   // インスタンスのあるコマンドだけを範囲ごとに前へ詰めたもの(command_stride バイト)。
                              // [0, normal_groups) が普通の組、[normal_groups, normal_groups + fade_groups) がフェード中の組で、
                              // それぞれの中はマテリアルの種類の順の範囲(class_group_counts 個ずつ)
        rg_buffer counts;     // 範囲ごとの詰めたコマンドの数(u32 × shader::cull_range_count。ExecuteIndirect のカウントバッファ)
        rg_buffer visible;    // 見えるインスタンスのリスト(u32 のインスタンス番号)
        rg_buffer instances;  // インスタンスのバッファ(常駐描画シーン。読むだけ)
        rg_buffer previous_worlds;
        rg_buffer instance_meshes;
        rg_buffer groups;
        rg_buffer instance_deforms;
        rg_buffer deformed_positions;            // 変形済みの頂点の位置(スキンのあるインスタンスが無ければ無効)
        rg_buffer deformed_previous_positions;
        rg_buffer deformed_attributes;
        u32 normal_groups = 0;   // 普通の組の数(範囲ごとのコマンドの数の最大)
        u32 fade_groups = 0;     // フェード中の組の数(LOD の切り替えのフェードを使うパスだけ。使わなければ 0 で、可視リストも普通の組の分だけ)
        std::array<u32, shader::material_class_count> class_group_counts = {};   // 普通の組のうち、マテリアルの種類ごとの組の数(フェード中の組も同じ)
        // まとめてカリングした視点ごとの先頭(コマンドの番号、数のバッファの u32 の番号、可視リストの要素の番号。1 つなら 0)
        u32 command_offset = 0;
        u32 count_offset = 0;
        u32 visible_offset = 0;
        explicit operator bool() const noexcept { return normal_groups > 0; }

        // set のどれかの組があるか(描くパイプラインに切り替える前に見る)
        bool has_groups( const indirect_draw_set& set ) const noexcept
        {
            for( u32 k = 0; k < shader::material_class_count; ++k )
            {
                const u8 bit = indirect_draw_set::class_bit( k );
                if( class_group_counts[ k ] > 0 && ( ( set.normal & bit ) != 0 || ( fade_groups > 0 && ( set.fade & bit ) != 0 ) ) )
                {
                    return true;
                }
            }
            return false;
        }
    };

    // LOD の選び方(カリングの compute shader がインスタンスごとに選ぶ)。
    // LOD l は「誤差(メッシュ空間)× インスタンスの倍率 × factor ≤ カメラから境界球までの距離」なら使え、使える中で一番粗い LOD を描く。
    // 前のフレームの LOD より粗くするときは距離に 0.8 を掛ける(境目で行き来しない)。前のフレームの LOD は gpu_scene が2組持ち、
    // write のパス(メインのカメラ)が次の組に書く。どのパスも前のフレームの LOD を読むので、同じフレームのパスは同じ LOD を選ぶ
    struct lod_selection
    {
        glm::vec3 camera = glm::vec3( 0.0f );   // LOD を選ぶ基準の位置(影のパスでもメインのカメラの位置)
        float factor = 0.0f;                     // 画面の高さの半分 × 投影の倍率 ÷ 許す画素数。0 なら LOD 0 だけ
        u32 forced = ~0u;                        // ~0u でなければ、この LOD に固定する
        u32 offset = 0;                          // 選んだ LOD に足す数(粗くする)
        bool write = false;                      // 選んだ LOD を GPU に残す(メインのパスだけ true にする)
        float fade_step = 0.0f;                  // write のとき、切り替えのフェードを 1 フレームに進める割合(0 ならすぐ切り替える)
        u32 slot = 0;                            // LOD の状態の枠(scene_source::lod_slot。ビューごと)

        // ビューのメインのカメラ(ジッターなし)と lod_settings(render_view::parameters)から作る(write なら fade_time と delta_time から fade_step も)
        static lod_selection from( const render_view& view, u32 byte_offset = 0, bool writable = false ) noexcept;
    };

    // カリングの条件(視点ごと)
    struct cull_options
    {
        u32 required_flags = 0;           // このフラグ(shader::instance_flag_*)をすべて持つインスタンスだけを描く
        u32 excluded_flags = 0;           // このフラグをどれか持つインスタンスは描かない(shader::instance_flag_*)
        bool ignore_near_plane = false;   // 近平面で切らない(シャドウマップ: 光源の手前にある遮蔽物も描く)
        lod_selection lod;                // LOD の選び方(既定は LOD 0 だけ)
    };

    // 1 つの視点(複数の視点をまとめてカリングするときの1つ)
    struct cull_view_desc
    {
        math::frustum frustum;
        cull_options options;
    };

    // GPU 駆動描画: 常駐描画シーンのインスタンスを GPU で視錐台カリングし、
    // 描画グループ(メッシュ, サブメッシュ)ごとに1コマンドの ExecuteIndirect で描く。
    //
    // 使い方(レンダーグラフ):
    //     indirect_draw_list list = indirect.add_cull_passes( graph, scene, frustum, "main" );
    //     graph.add_pass<...>( "opaque", ..., [ & ]( rg_builder& builder, ... ) {
    //         indirect.read( builder, list );             // 描くパスで読み取りを宣言する
    //         builder.color_target( ... );
    //     }, [ = ]( ..., rg_context& context ) {
    //         context.commands().set_pipeline( pipeline );  // 頂点シェーダーは ne_resolve_instance() でインスタンスを求める
    //         context.commands().set_constant_buffer( frame );
    //         indirect.draw( context, list );
    //     } );
    //
    // パス: {name}.cull_reset(コマンドをインスタンス数 0 で書く)→ {name}.cull(数える)→ {name}.cull_compact(インスタンスのある
    // コマンドだけを詰める)。描くのは ExecuteIndirect にカウントバッファを渡して、詰めた数だけ(空の描画コマンドを処理させない)。
    // コマンド(40 バイト): index_buffer_view(16) + ルート定数 draw_id(4) + draw_indexed(20)
    class indirect_renderer final : non_copyable
    {
    public:
        static constexpr u32 command_stride = 40;
        static constexpr u32 max_views = 256;   // 1 回のカリングで扱える視点の数の上限

        // shader_directory: ne.instance_cull.*.cso のあるフォルダ(通常は <実行ファイルのフォルダ>/shaders)
        static result<std::unique_ptr<indirect_renderer>> create( rhi::device& device,
                                                                  const std::filesystem::path& shader_directory );

        // コマンドの作成(reset)とカリング(cull)のパスを追加する。描くものが無ければ空の一覧を返す。
        // instances を渡すと、そのインスタンス(gpu_scene::instances() の番号)だけをカリングする(選んだ物の輪郭線など。
        // 範囲の外の番号は捨てる。空なら描くものは無い)。絞ったカリングは LOD を書かない(lod.write はアサート)
        indirect_draw_list add_cull_passes( render_graph& graph, const gpu_scene& gpu, const math::frustum& frustum,
                                            std::string_view name, const cull_options& options = {},
                                            std::optional<std::span<const u32>> instances = std::nullopt );

        // 複数の視点(点光源の 6 面、カスケードなど)を、まとめて同じ 3 パスでカリングする(dispatch の y が視点)。
        // 返す一覧は views と同じ順で、バッファを共有し先頭(command_offset など)だけが違う。
        // 視点ごとに条件(フラグ・LOD)を変えられる。LOD を書く(lod.write)のは視点が1つのときだけ。視点は max_views まで
        std::vector<indirect_draw_list> add_cull_passes( render_graph& graph, const gpu_scene& gpu, std::span<const cull_view_desc> views,
                                                         std::string_view name, std::optional<std::span<const u32>> instances = std::nullopt );

        // 描くパスの setup で呼ぶ(コマンド・可視リスト・シーンのバッファの読み取りを宣言する)
        void read( rg_builder& builder, const indirect_draw_list& list ) const;

        using draw_set = indirect_draw_set;

        // 描くパスの execute で呼ぶ。パイプラインと b1 の定数は呼ぶ側で設定しておく。
        // 組の種類ごとに別のパイプライン(両面なら裏面を捨てない、抜くならピクセルを捨てる、など)で描くなら、
        // set でその種類を選んで呼ぶ(無い種類は何もしない)。set を省くと全部を同じパイプラインで描く
        void draw( rg_context& context, const indirect_draw_list& list, draw_set set = {} ) const;

    private:
        explicit indirect_renderer( rhi::device& device ) : m_device( device ) {}

        rhi::device& m_device;
        rhi::unique_pipeline m_reset_pipeline;
        rhi::unique_pipeline m_cull_pipeline;
        rhi::unique_pipeline m_compact_pipeline;
        rhi::unique_handle<rhi::command_signature_handle> m_signature;
    };
}
