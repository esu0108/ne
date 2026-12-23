#pragma once

// ツールチップ: 要素の説明の文字を、ポインタを乗せてしばらくすると近くに出す。
//
//   doc.set_tooltip( button, "新しい地形を作る" );   // .nui なら <box id="new" tooltip="@hud.new_terrain_hint"/>
//   ui::tooltip tip( doc, input );                    // document に 1 つ(app::ui_screen は自分で持つ)
//   tip.process();                                    // 毎フレーム、interaction::process() の後、document::update() の前に
//
// - 出すのは、乗っている要素から見て一番近い先祖(自分を含む)のもの。キーボード・ゲームパッドで選んだ要素のものも出す
//   (最後に動かした方)。止めた要素(:disabled)のものも出す(押せない理由を書ける)
// - 出している間に隣の要素へ移ったら待たずに替える。ボタンを押すか決定したら隠し、ほかの要素へ移るまで出さない
// - 場所: ポインタの下(選んだ要素ならその下)。画面の下に入らなければ上に出し、左右は画面の中に収める
// - 重なり: ルートの子の中で一番手前(z-index)
// - 見た目は組み込みのスタイルシート(.ne-tooltip > .ne-tooltip-text。幅は max-width で折り返す)。アプリのスタイルシートで上書きできる
// - document と interaction はこれより長く生きること

#include "ne/core/types.h"
#include "ne/ui/document.h"
#include "ne/ui/interaction.h"

namespace ne::ui
{
    struct tooltip_options
    {
        float delay = 0.5f;    // 乗ってから出すまで(秒)
        float linger = 0.2f;   // 隠れてからこの間に次の要素へ移ったら、待たずに出す(秒。ボタンの間の隙間を通るとき)
    };

    class tooltip final : public document_component, non_copyable
    {
    public:
        tooltip( document& doc, interaction& input, const tooltip_options& options = {} );
        ~tooltip();

        void process();
        bool shown() const noexcept { return m_box.valid(); }
        node box() const noexcept { return m_box; }         // 出しているツールチップの要素(出していなければ空)
        node target() const noexcept { return m_target; }   // 説明している(待っている)要素

        bool after_layout() override;

    private:
        node described( node from ) const noexcept;   // from から見て一番近い、ツールチップのある先祖(自分を含む)
        void choose_target();
        bool pressed_now() const noexcept;
        void show();
        void hide();

        document& m_doc;
        interaction& m_input;
        tooltip_options m_options;
        node m_hovered;             // ポインタで選んだもの
        node m_focused;             // キーボード・ゲームパッドで選んだもの
        bool m_by_focus = false;    // 最後に動かしたのはキーボード・ゲームパッド
        node m_target;
        float m_waited = 0.0f;      // m_target に来てからの時間
        float m_hidden = 0.0f;      // 隠れてからの時間(linger を超えたら、次は delay だけ待つ)
        bool m_dismissed = false;   // 押したので、ほかの要素へ移るまで出さない
        node m_box;
        node m_text;
        glm::vec2 m_cursor = glm::vec2( 0.0f );   // 出したときのポインタ(物理ピクセル)
    };
}
