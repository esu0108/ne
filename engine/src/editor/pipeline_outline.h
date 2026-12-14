#pragma once

// レンダーパイプラインのタブの左の列(pipeline_document が作る): フェーズごとの見出しの下に機能のカード。
//
// - 見出し: フェーズの表示名(左にフェーズの色の線)、機能の数、フェーズの GPU 時間の合計、「＋」
// - カード: つまみ、種類のアイコン(グループの色)、表示名、id と種類、GPU 時間とフレームの中の割合の棒(feature_catalog.h)
// - 機能の無いフェーズには「＋ 機能を追加」の枠(押すと「＋」と同じ)
// - 定義は変えない。操作は頼み(requests())にして pipeline_document が定義に掛け、rebuild() で並べ直す
// - 押すと select。「＋」はそのフェーズに置ける種類(set_addable())を feature_picker で選んで add(無ければ押せない)。ドラッグで move
//   (落とした所: 見出しの上はフェーズの最初、カードの上半分はその前・下半分は後、フェーズの残りの所はフェーズの最後。一番下より下は最後のフェーズの最後)。
//   右クリックで上へ・下へ・削除
// - 落とす所には 2px の線を行の間に出す

#include "ne/app/application.h"
#include "ne/editor/text_catalog.h"
#include "ne/ui/context_menu.h"
#include "ne/ui/document.h"
#include "ne/ui/interaction.h"
#include "ne/ui/style_sheet.h"

#include "feature_picker.h"
#include "outline_drag.h"
#include "pipeline_model.h"
#include "shared_style_sheet.h"

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ne::editor
{
    enum class outline_request_kind : u8
    {
        select,
        add,         // phase に type を足す
        move,        // id を phase の before の前へ(無ければフェーズの最後)
        move_up,
        move_down,
        remove,
    };

    struct outline_request
    {
        outline_request_kind kind = outline_request_kind::select;
        std::string id;
        render::render_phase phase = render::render_phase::opaque;
        std::string type;
        std::optional<std::string> before;
    };

    class pipeline_outline final : non_copyable
    {
    public:
        pipeline_outline( ui::document& doc, ui::interaction& input, ui::ui_root& root, ui::node parent, const text_catalog& texts,
                          ui::clipboard* board = nullptr );
        ~pipeline_outline();
        pipeline_outline( pipeline_outline&& ) = delete;
        pipeline_outline& operator=( pipeline_outline&& ) = delete;

        void rebuild( const pipeline_model& model, std::string_view selected );
        void set_selected( std::string_view id );
        void set_times( const std::vector<render::rg_pass_timing>* timings );   // 機能ごとの測った GPU 時間の合計(無ければ消す)
        // 足せる種類と置けるフェーズ(名前の順)。「＋」はそのフェーズに置ける種類だけを出し、無ければ押せない。ドラッグも置けるフェーズにだけ落とせる
        void set_addable( std::vector<render::feature_type_info> types );

        void process();
        std::span<const outline_request> requests() const noexcept { return m_requests; }

        // 調べる・テスト用
        static std::string_view style_text() noexcept;
        ui::node feature_row( std::string_view id ) const noexcept;
        ui::node add_button( render::render_phase phase ) const noexcept;
        ui::node empty_slot( render::render_phase phase ) const noexcept;   // 機能の無いフェーズの「＋ 機能を追加」(あれば)
        ui::node time_bar( std::string_view id ) const noexcept;           // カードの割合の棒の中身
        ui::node phase_time( render::render_phase phase ) const noexcept;  // 見出しのフェーズの合計
        ui::context_menu& menu() noexcept { return m_menu; }               // 右クリックのメニュー(と、種類を知る前の「読み込み中」)
        feature_picker& picker() noexcept { return m_picker; }
        std::optional<drop_position> drop_target( glm::vec2 point ) const { return m_drag->drop_target( point ); }   // point は物理ピクセル

    private:
        struct phase_nodes
        {
            render::render_phase phase = render::render_phase::opaque;
            ui::node header;
            ui::node add;
            ui::node time;
            ui::node empty;   // 機能が無ければ「＋ 機能を追加」
        };
        struct feature_nodes
        {
            std::string id;
            std::string type;
            render::render_phase phase = render::render_phase::opaque;
            ui::node box;
            ui::node time;
            ui::node bar;
            bool first = false;   // フェーズの最初
            bool last = false;    // フェーズの最後
        };
        enum class menu_kind : u8
        {
            none,
            feature,
        };

        const feature_nodes* find( std::string_view id ) const noexcept;
        std::vector<std::string> types_for( render::render_phase phase ) const;   // そのフェーズに置ける種類の名前
        void open_picker( const phase_nodes& p );
        void update_allowed();   // 「＋」を押せるか・置けないフェーズにある行のマーク(pl-wrong)
        void handle_menu();

        ui::document& m_doc;
        ui::interaction& m_input;
        const text_catalog& m_texts;
        shared_style_sheet m_sheet;
        shared_style_sheet m_group_sheet;   // 機能のグループの色(feature_group_style())
        ui::node m_box;
        ui::context_menu m_menu;
        feature_picker m_picker;
        std::vector<phase_nodes> m_phases;
        std::vector<feature_nodes> m_features;
        std::vector<render::feature_type_info> m_addable;
        std::vector<std::string> m_used_types;   // パイプラインにある種類
        std::vector<outline_request> m_requests;
        std::optional<outline_drag> m_drag;   // 並べ替え(m_box を作ってから)
        menu_kind m_menu_kind = menu_kind::none;
        render::render_phase m_picker_phase = render::render_phase::opaque;
        std::string m_menu_target;
    };
}
