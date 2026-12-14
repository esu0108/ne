/* ui_sandbox の左のパネル(インベントリ)の見た目。
   ui_sandbox を動かしたままこのファイルを保存すると、読み直して見た目が変わる(ホットリロード)。

   乗ると明るく、押すと暗く(半透明の白い地は黒く沈める)、選ぶと紫、キーボード・ゲームパッドで選んだら白い枠。
   枠線の太さは状態で変えない(変えると並べ直しになる)。押したときはすぐ、それ以外は $fade で色を変える。 */

$accent: #7f5af0;
$accent-hover: #9677f2;
$accent-pressed: #593fa8;
$ring: #ffffffe6;
$fade: 0.12s ease-out;

/* 並べ方(要素の木は inventory.nui) */
.inventory {
    position: absolute;
    left: 24px;
    top: 80px;
    width: 380px;
    height: 70%;
    flex-direction: column;
    background: #1e2230f2;
    border-radius: 18px;
    border: 1px #ffffff22;
    box-shadow: 0 14px 40px #00000099;
}
.header { align-items: center; padding: 12px 16px; gap: 8px; }
.title { flex-grow: 1; font-size: 20px; white-space: nowrap; }
.count { font-size: 12px; white-space: nowrap; color: #ffffff80; }
.close { width: 28px; height: 28px; justify-content: center; align-items: center; }
.close-mark { font-size: 16px; white-space: nowrap; }
.tabs { flex-wrap: wrap; gap: 6px; padding: 0 16px; }
.chip { padding: 5px 12px; }
.label { font-size: 12px; white-space: nowrap; }
.search-slot { flex-shrink: 0; margin: 10px 12px 0 12px; }   /* 切り抜く要素は min が auto でも 0 まで縮むので、縮めない */
.items {
    flex-grow: 1;
    flex-shrink: 1;
    flex-basis: 0;        /* 中身の大きさを基準にせず、残りの高さを使う(中身が多いとほかの行まで縮めてしまう) */
    min-height: 0;
    margin: 12px 12px 0 12px;
    overflow: scroll;
    background: #00000040;
    border-radius: 14px;
}
.description { flex-shrink: 0; margin: 10px 16px 0 16px; font-size: 13px; line-height: 1.5; }
/* ステータス: 90px 以上の列を幅に収まるだけ並べ、余りは等しく分ける(パネルの幅で列の数が変わる) */
.stats {
    display: grid;
    grid-template-columns: repeat( auto-fill, minmax( 90px, 1fr ) );
    gap: 6px;
    flex-shrink: 0;
    margin: 8px 16px 0 16px;
}
.stats.empty { display: none; }
.stat { flex-direction: column; gap: 1px; padding: 5px 10px; background: #ffffff0d; border-radius: 8px; }
.stat-label { font-size: 11px; white-space: nowrap; color: #ffffff80; }
.stat-value { font-size: 15px; font-weight: bold; white-space: nowrap; }
.toasts { position: absolute; right: 16px; bottom: 64px; flex-direction: column; gap: 6px; pointer-events: none; }
.footer { justify-content: end; gap: 8px; padding: 12px; }
.button { padding: 8px 18px; }
.button-label { font-size: 13px; white-space: nowrap; }
.card { flex-direction: column; align-items: center; padding: 4px; gap: 4px; }   /* 枠線 2 と合わせて 6 */
.card-name { font-size: 11px; white-space: nowrap; }
.toast { padding: 8px 12px; }
.toast-text { font-size: 12px; white-space: nowrap; }
.combo { position: absolute; left: 420px; top: 96px; font-size: 34px; white-space: nowrap; }

/* 文字の太さ(見出しと、選んだ札) */
.title { font-weight: bold; }
.chip .label { font-weight: 500; }
.chip:selected .label { font-weight: bold; }

/* 押せる要素(閉じる・札・下のボタン) */
.control {
    focusable: true;
    cursor: pointer;
    border: 1.5px transparent;
    transition: all $fade;
}
.control:pressed { transition: none; }

.close { background: #ffffff14; border-radius: 14px; }
.close:hover { background: #ffffff30; }
.close:pressed { background: #00000048; }

.chip { background: #ffffff14; border-radius: 12px; }
.chip:hover { background: #ffffff30; }
.chip:pressed { background: #00000048; }
.chip:selected { background: $accent; }
.chip:selected:hover { background: $accent-hover; }
.chip:selected:pressed { background: $accent-pressed; }

.button { border-radius: 16px; }
.outline { background: transparent; border-color: #ffffff66; }
.outline:hover { background: #ffffff1c; }
.outline:pressed { background: #00000030; }
.danger { background: #e45858; }
.danger:hover { background: #e87676; }
.danger:pressed { background: #9f3d3d; }

/* .outline の枠線より詳しいので勝つ */
.control:focus-visible { border-color: $ring; }

/* アイテム */
.card {
    focusable: true;
    cursor: pointer;
    background: #ffffff10;
    border-radius: 10px;
    border: 2px transparent;
    transition: all $fade;
}
.card:hover { background: #ffffff2c; }
.card:pressed { background: #00000048; transition: none; }
.card:selected { background: #7f5af040; border-color: $accent; }
.card:selected:hover { background: #7f5af05c; }
.card:selected:pressed { background: #593fa870; }
.card:focus-visible { border-color: $ring; }   /* .card:selected と同じ詳しさで後なので勝つ */

/* 検索フィールド */
.search {
    background: #00000059;
    border-radius: 8px;
    border: 1.5px #ffffff22;
    transition: border-color 0.2s ease-out;
}
.search:hover { border-color: #ffffff44; }
.search:focus { border-color: $accent; }

/* 選んだアイテムの説明(リッチテキスト。<span class=…> の見た目) */
.description { color: #ffffffcc; }
.fire { color: #ff7a3d; font-weight: bold; text-glow: 4px #ff5a1f66; }
.heal { color: #7cf29a; font-weight: bold; }
.rarity { color: #ffd54a; }
.hint { color: #ffffff66; }

/* 変形とキーフレームのアニメーション */
.card:hover { transform: translateY(-2px) scale(1.04) rotate(-2deg); }   /* .card の transition: all で動く(少し傾ける) */
.card:pressed { transform: scale(0.97); }
.card:selected { animation: pulse 1.4s ease-in-out infinite alternate; }
@keyframes pulse { to { border-color: #c9b6ff; box-shadow: 0 0 14px #7f5af099; } }

/* 続けて選んだ数(選ぶたびに restart_animations で弾む) */
.combo {
    color: #ffd54a;
    font-weight: bold;
    text-outline: 2px #3a2000;
    text-glow: 8px #ff8a0066;
    transform-origin: left center;
    animation: combo-pop 0.35s ease-out;
}
.combo.idle { animation: combo-out 0.4s ease-in forwards; }
@keyframes combo-pop { from { transform: scale(1.6) rotate(-14deg); opacity: 0.4; } 60% { transform: scale(0.92) rotate(4deg); } to { transform: scale(1); } }
@keyframes combo-out { to { opacity: 0; transform: translateY(-12px); } }

/* 捨てたときの通知 */
.toast {
    background: #2b3145f2;
    border: 1px #ffffff22;
    border-radius: 8px;
    box-shadow: 0 6px 18px #00000080;
    animation: toast-in 0.3s ease-out;
}
.toast.leaving { animation: toast-out 0.35s ease-in forwards; }
@keyframes toast-in { from { transform: translateY(24px) rotate(-6deg); opacity: 0; } 70% { transform: rotate(2deg); } to { transform: none; } }
@keyframes toast-out { to { transform: translateX(40px); opacity: 0; } }

/* ログ(右下)。項目の高さは文の長さで変わる(ui::virtual_list が測って並べる) */
.log {
    position: absolute;
    right: 24px;
    bottom: 24px;
    width: 420px;
    height: 360px;
    flex-direction: column;
    background: #1e2230f2;
    border-radius: 18px;
    border: 1px #ffffff22;
    box-shadow: 0 14px 40px #00000099;
}
.log-header { align-items: center; padding: 10px 16px 8px 16px; gap: 8px; }
.log-title { flex-grow: 1; font-size: 16px; font-weight: bold; white-space: nowrap; }
.log-items {
    flex-grow: 1;
    flex-shrink: 1;
    flex-basis: 0;
    min-height: 0;
    margin: 0 10px;
    overflow: scroll;
    background: #00000040;
    border-radius: 12px;
}
.message {
    flex-direction: column;
    gap: 2px;
    padding: 6px 10px;
    background: #ffffff0c;
    border-radius: 10px;
}
.message.mine { background: #7f5af033; }
.message.notice { background: #ffd54a14; }
.author { font-size: 11px; white-space: nowrap; }
.body { font-size: 13px; line-height: 1.4; color: #ffffffdd; }
.time { color: #ffffff55; }
.name-0 { color: #6fc3ff; font-weight: bold; }
.name-1 { color: #ff9f6f; font-weight: bold; }
.name-2 { color: #8be38b; font-weight: bold; }
.name-3 { color: #ffd54a; font-weight: bold; }
.name-4 { color: #c9b6ff; font-weight: bold; }
.log-input { flex-shrink: 0; margin: 8px 10px 10px 10px; }

/* 一番下から離れたときだけ出る「新しいメッセージ」 */
.latest {
    display: none;
    position: absolute;
    right: 24px;
    bottom: 56px;
    padding: 5px 12px;
    background: $accent;
    border-radius: 12px;
    box-shadow: 0 4px 12px #00000080;
}
.latest.shown { display: flex; }
.latest:hover { background: $accent-hover; }
.latest:pressed { background: $accent-pressed; }
.latest-label { font-size: 12px; white-space: nowrap; }

/* 右クリックのメニュー・メニューバーのメニュー(ui_root のポップアップのレイヤーにも重ねる)。
   組み込みの見た目(ui::context_menu)の上に重なり、同じ詳しさならこちらが勝つ */
.menu { background: #1e2230f8; border-color: #ffffff2a; }
.menu-item:selected { background: $accent; }
