#pragma once

// エディタがシーンのパネルのパイプラインに足す機能(ツール)の決まり。editor_pipeline() / editor_runtime_desc()(ne/editor/editor_app.h)の
// 中身と、パイプラインの編集(pipeline_model・pipeline_document)が見る決まりをここにまとめる。
//
// - 足す機能の id はどれも editor_ で始まる(ゲームの定義には持たず、編集でも使わせない)
// - ne.pick・ne.outline・ne.environment_capture・ne.material_preview・ne.mesh_preview はエディタだけの種類(ゲームの定義には足せない)。
//   ne.debug_draw はゲームも使う
// - テクスチャに描くビューのパイプライン(runtime_desc::view_pipelines)は 4 つ: シーンのパネル、ゲームのパネル、マテリアルの確認、メッシュの確認

#include "ne/core/types.h"
#include "ne/render/render_feature.h"
#include "ne/render/render_pipeline.h"

#include <array>
#include <span>
#include <string_view>

namespace ne::editor
{
    // テクスチャに描くビューのパイプラインの番号(runtime_desc::view_pipelines。editor_runtime_desc() が並べる)
    namespace view_pipelines
    {
        inline constexpr u32 scene = 0;              // シーンのパネル(ゲームの定義にツールを足したもの)
        inline constexpr u32 game = 1;               // ゲームのパネル(ゲームの定義のまま)
        inline constexpr u32 material_preview = 2;   // マテリアルのタブの球(app::material_preview_pipeline)
        inline constexpr u32 mesh_preview = 3;       // メッシュのタブの 3D(app::mesh_preview_pipeline)
    }

    struct editor_feature
    {
        render::render_phase phase = render::render_phase::output;
        std::string_view id;
        std::string_view type;
        std::array<std::string_view, 2> before{};   // 同じフェーズのこの種類の前に足す(無ければフェーズの最後)
    };

    inline constexpr std::string_view editor_feature_prefix = "editor_";

    std::span<const editor_feature> editor_features() noexcept;
    constexpr bool is_editor_feature_id( std::string_view id ) noexcept { return id.starts_with( editor_feature_prefix ); }
    bool is_editor_feature_type( std::string_view type ) noexcept;   // エディタだけの種類(ゲームの定義には足せない)

    // 種類の置けるフェーズ(types に無ければどのフェーズでも。レポートが届く前・登録していない種類)
    render::render_phase_set allowed_phases( std::span<const render::feature_type_info> types, std::string_view type ) noexcept;
}
