#pragma once

// pipeline_outline のドラッグでの並べ替え: 落とす所を決め、2px の線を行の間に出し、列の端に近ければずらす。
//
//   drag.set_layout( phases, features );          // 並べ直したら(見出しと行の要素。フェーズの順)
//   drag.begin( id, allowed_phases, point );       // drag_start
//   drag.move( point );                            // drag: 線を出す
//   if( auto m = drag.end( point ) ) { 動かす }    // drag_end: 置ける所で、動くときだけ
//   drag.update();                                 // 毎フレーム: 端に近ければずらす
//
// 落とす所: 見出しの上はフェーズの最初、行の上半分はその前・下半分は後、フェーズの残りの所(空のフェーズの枠など)はフェーズの最後。
// フェーズの場所は見出しの上端から次のフェーズの見出しの上端まで(最後のフェーズは下の端まで)。ドラッグしている機能を置けないフェーズには落とせない

#include "ne/core/types.h"
#include "ne/render/render_feature.h"
#include "ne/ui/document.h"

#include <glm/glm.hpp>

#include <optional>
#include <string>
#include <vector>

namespace ne::editor
{
    // 落とす所(フェーズと、前に置く機能。無ければフェーズの最後)
    struct drop_position
    {
        render::render_phase phase = render::render_phase::opaque;
        std::optional<std::string> before;
        friend bool operator==( const drop_position&, const drop_position& ) = default;
    };

    // ドラッグを終えて動かす機能と行き先
    struct drop_move
    {
        std::string id;
        drop_position to;
    };

    class outline_drag final : non_copyable
    {
    public:
        struct phase_item
        {
            render::render_phase phase = render::render_phase::opaque;
            ui::node header;
        };
        struct feature_item
        {
            std::string id;
            render::render_phase phase = render::render_phase::opaque;
            ui::node box;
        };

        // box はスクロールする列(線はその子にする)
        outline_drag( ui::document& doc, ui::node box ) : m_doc( doc ), m_box( box ) {}

        // 並べ直した(前の線の要素は列と一緒に消えている)
        void set_layout( std::vector<phase_item> phases, std::vector<feature_item> items );

        std::optional<drop_position> drop_target( glm::vec2 point ) const;   // point は物理ピクセル(置けるかは見ない)

        void begin( std::string id, render::render_phase_set allowed, glm::vec2 point );
        void move( glm::vec2 point );
        std::optional<drop_move> end( glm::vec2 point );   // 置ける所で、動くとき
        void update();                                          // 端に近ければずらす
        bool dragging() const noexcept { return !m_id.empty(); }
        ui::node line() const noexcept { return m_line; }

    private:
        std::optional<drop_position> allowed_target( glm::vec2 point ) const;
        void show( const std::optional<drop_position>& target );

        ui::document& m_doc;
        ui::node m_box;
        std::vector<phase_item> m_phases;
        std::vector<feature_item> m_features;
        std::string m_id;   // ドラッグしている機能
        render::render_phase_set m_allowed;
        glm::vec2 m_point = glm::vec2( 0.0f );   // 最後の位置(物理ピクセル)
        ui::node m_line;                         // 落とす所の線(ドラッグの間だけ)
        std::optional<drop_position> m_shown;
    };
}
