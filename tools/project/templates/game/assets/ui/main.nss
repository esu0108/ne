/* {{name}} の画面の UI の見た目(要素の木は main.nui)。
   書き方は CSS に近い: .クラス { 名前: 値; }、:hover(乗っている)・:pressed(押している)、$名前 は変数。 */

$panel: #141824e6;
$text: #ffffffee;
$text-muted: #ffffff99;

.hud {
    position: absolute;
    left: 24px;
    top: 24px;
    width: 320px;
    flex-direction: column;
    padding: 14px 18px;
    gap: 6px;
    background: $panel;
    border-radius: 12px;
    border: 1px #ffffff26;
}
.title { font-size: 20px; font-weight: bold; color: $text; white-space: nowrap; }
.hint { font-size: 13px; color: $text-muted; }
.content { min-height: 24px; flex-direction: column; gap: 4px; }
.language { font-size: 15px; color: $text; }
.button { height: 30px; padding: 0 14px; margin-top: 6px; border-radius: 8px; background: #ffffff1a; justify-content: center; align-items: center; cursor: pointer; focusable: true; transition: all 0.12s ease-out; }
.button:hover { background: #ffffff33; }
.button:pressed { background: #ffffff4d; }
.button:focus { background: #4c8dff80; }   /* キー・十字キーで選んでいる */
.button-label { font-size: 13px; color: $text; white-space: nowrap; }
