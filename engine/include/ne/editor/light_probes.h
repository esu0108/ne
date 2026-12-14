#pragma once

// ライトプローブのエディタのツール:
// - light_probe_bake_session: ボリュームの全体をベイクして(カメラから遠いブリックも)、すべてのブリックの値を集める
//   (render::light_probe_bake。終わったら save_light_probes() で書く)。
// - save_light_probes(): ボリュームの値(render::light_probe_volume_values。ne.light_probes が読み戻したもの)を、元ファイルの .nprobes に書く。
//   読み戻すのは GPU に置いているブリックだけなので、前のファイルが同じ形(配置・大きさ・数)なら、それ以外のブリックは前の値を残す。
//   書いたファイルを ne_cook が変換すると、次に起動したときの初めの値になる(ボリュームの配置・大きさ・数が同じなら、ベイクせずに使う)。
// - draw_light_probe_bounds(): ボリュームの範囲の枠だけ(エディタのシーンのパネル)。
// - draw_light_probe_volume(): ボリュームの範囲(枠と、環境光へ戻していく端の内側の枠)、ブリック(4³ のプローブ)の境目の格子、
//   プローブの位置の十字を、デバッグ描画の線で描く(インスペクタで選んだボリュームに使う。間隔は ne.light_probes と同じ設定で、
//   シーンのすべてのボリュームから決める)。十字が max_marks、格子の線が max_grid_lines を超える広いボリュームは、カメラから
//   mark_distance の中だけを描く(カメラを渡さなければ省く)。
//
//   // ゲームスレッド: 読み戻しを頼み、数フレーム後の render_result::outputs の render::light_probe_snapshots を書く
//   frame.packet.parameters.set( render::light_probe_readback{ ++request } );
//   if( const auto* probes = rendered.outputs.find<render::light_probe_snapshots>() )
//       for( const render::light_probe_snapshot& s : probes->snapshots ) { if( s.values ) { editor::save_light_probes( *s.values, path ); } }

#include "ne/app/application.h"
#include "ne/core/result.h"
#include "ne/render/light_probes.h"
#include "ne/scene/debug_draw.h"

#include <entt/entity/registry.hpp>

#include <filesystem>
#include <optional>
#include <span>
#include <vector>

namespace ne::editor
{
    // ボリュームの全体のベイク。start() で頼み(frame_packet::parameters に render::light_probe_bake を入れる)、毎フレーム receive() に
    // 描き終えた結果(render_result::outputs の render::light_probe_bake_results)を渡す
    //
    //   if( key_pressed ) { session.start( frame.packet, volume ); }
    //   if( auto done = session.receive( frame.rendered ) ) { if( *done ) { editor::save_light_probes( **done, path ); } }
    class light_probe_bake_session
    {
    public:
        // ボリューム volume(scene::light_probe_volume のエンティティ)の全体のベイクを始める(前のものは捨てる)
        void start( app::frame_packet& packet, entt::entity volume );
        // 届いた結果を溜める。全部そろったらボリュームの値(すべてのブリック)を、失敗したらエラーを返す。まだなら nullopt
        std::optional<result<render::light_probe_volume_values>> receive( std::span<const app::render_result> rendered );

        bool active() const noexcept { return m_request != 0; }
        u32 done() const noexcept { return m_done; }
        u32 total() const noexcept { return m_total; }

    private:
        u64 m_next = 1;
        u64 m_request = 0;
        u64 m_key = 0;
        u32 m_done = 0;
        u32 m_total = 0;
        render::light_probe_volume_values m_result;   // 届いたブリック
    };

    // ボリュームの値を元ファイル(ブリックの中身を持つ .nprobes)にする。previous が同じ形(配置・大きさ・数)の元ファイルなら、
    // values に無いブリックはそれを残す。ファイルの GUID は空(ne_cook がメタファイルの GUID に直す)
    std::vector<std::byte> light_probe_source_file( const render::light_probe_volume_values& values, std::span<const std::byte> previous = {} );

    // light_probe_source_file() で path に書く(前のファイルがあれば previous にする)。
    // 一時ファイルに書いてから置き換える(書いている途中で止まっても、前のファイルが残る)
    result<void> save_light_probes( const render::light_probe_volume_values& values, const std::filesystem::path& path );

    struct light_probe_draw_options
    {
        render::light_probe_settings settings;   // ne.light_probes の設定(max_probes・min_spacing・stream_distance で間隔が決まる)
        std::optional<glm::vec3> camera;         // カメラの位置(広いボリュームで、カメラの近くだけを描くとき)
        float mark_distance = 16.0f;             // 広いボリュームで描く範囲(カメラからの距離。メートル)
        u32 max_marks = 8192;                    // 十字の数の上限(超えるボリュームは近くだけ。十字 1 つは 6 頂点)
        u32 max_grid_lines = 4096;               // ブリックの格子の線の数の上限(超えるボリュームは近くだけ)
    };

    // 有効なボリュームの枠の色
    inline constexpr glm::vec4 light_probe_volume_color = { 0.3f, 0.9f, 1.0f, 1.0f };
    inline constexpr glm::vec4 light_probe_volume_off_color = { 0.6f, 0.6f, 0.6f, 1.0f };

    // ボリュームの範囲の枠だけ(物の陰でも見える。間隔を使わないので、ne.light_probes の設定は要らない)。描いたら true
    bool draw_light_probe_bounds( const entt::registry& registry, entt::entity entity, scene::debug_draw& debug, float width = 1.5f );

    // entity が scene::light_probe_volume と transform を持っていれば描く。描いたら true
    bool draw_light_probe_volume( const entt::registry& registry, entt::entity entity, scene::debug_draw& debug, const light_probe_draw_options& options = {} );
}
