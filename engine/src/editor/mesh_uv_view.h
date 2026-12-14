#pragma once

// メッシュのタブの UV の見せ方(mesh_document が使う)。canvas の要素 1 つに、UV の三角形の辺を 2D で描く。
//
// - [0, 1] の範囲は市松模様かサブメッシュのベースカラー(テクスチャがあればその絵、無ければ色)。外は暗いまま、範囲の枠を描く
// - 選んだサブメッシュの辺は強い色で、ほかは薄く描く(選んでいなければ全部同じ色)
// - ホイール: カーソルの所を動かさずに拡大・縮小。ドラッグ: 動かす。ダブルクリック: 全体
// - 辺は共有するものを 1 本にまとめ、max_edges で切る(切ったら truncated())。UV は左上が (0, 0)

#include "ne/core/types.h"
#include "ne/platform/input.h"
#include "ne/ui/document.h"
#include "ne/ui/interaction.h"
#include "ne/ui/style_sheet.h"

#include <glm/glm.hpp>

#include <cstddef>
#include <span>
#include <vector>

#include "shared_style_sheet.h"

namespace ne::editor
{
    enum class uv_background : u8
    {
        checker,      // 市松模様
        base_color,   // サブメッシュのベースカラー
    };

    class mesh_uv_view final : non_copyable
    {
    public:
        static constexpr std::size_t max_edges = 60000;

        mesh_uv_view( ui::document& doc, ui::interaction& input, ui::node parent );
        ~mesh_uv_view();

        // UV と、サブメッシュごとの三角形のインデックス
        void set_geometry( std::span<const glm::vec2> uvs, std::span<const std::span<const u32>> submeshes );
        void set_selected( i32 submesh ) noexcept { m_selected = submesh; }   // -1 なら無し
        // base_color の背景: テクスチャ(UI の画像のバインドレス番号。0 なら無し)と色
        void set_background( uv_background background, u32 texture, ui::color flat ) noexcept;
        void fit() noexcept;

        void process( const platform::input_state& raw );

        // 調べる・テスト用
        ui::node canvas() const noexcept { return m_canvas; }
        std::size_t edge_count() const noexcept { return m_edges.size(); }
        ui::color flat_color() const noexcept { return m_flat; }   // base_color の背景の色
        bool truncated() const noexcept { return m_truncated; }
        float zoom() const noexcept { return m_zoom; }
        glm::vec2 center() const noexcept { return m_center; }
        glm::vec2 to_screen( glm::vec2 uv, const ui::rect& area ) const noexcept;   // 物理ピクセル
        glm::vec2 to_uv( glm::vec2 screen, const ui::rect& area ) const noexcept;

    private:
        struct edge
        {
            glm::vec2 a;
            glm::vec2 b;
            u32 submesh = 0;
        };

        void paint( ui::draw_list& list, const ui::canvas_context& context ) const;
        float pixels_per_unit( const ui::rect& area ) const noexcept;

        ui::document& m_doc;
        ui::interaction& m_input;
        shared_style_sheet m_sheet;
        ui::node m_canvas;
        std::vector<edge> m_edges;
        bool m_truncated = false;
        i32 m_selected = -1;
        uv_background m_background = uv_background::checker;
        u32 m_texture = 0;
        ui::color m_flat = ui::color::white();
        glm::vec2 m_center = glm::vec2( 0.5f );   // 真ん中に見せる UV
        float m_zoom = 1.0f;                      // 1 で [0, 1] が収まる
        bool m_dragging = false;
    };
}
