#pragma once

// エディタ: ゲームの定義(app::runtime_desc)と、シーンの作り方・プレイのしかたを受け取り、同じゲームを編集する画面で開く。
// ゲームの実行ファイルは ne_editor をリンクしないので、エディタのコードは入らない。
//
//   // ゲーム: シーンを作る(build_scene)と、今のシーンでプレイを始める(start。エンティティは作らずにシーンから探す。scene::find_by_name())
//   ne::result<void> build_scene( ne::app::runtime& rt );
//   ne::result<std::unique_ptr<ne::app::application>> start( ne::app::runtime& rt );
//   // src/main.cpp(ゲーム): build_scene → start の順に呼ぶ
//   int main() { return ne::app::run( desc(), []( ne::app::runtime& rt ) -> ... { build_scene( rt ); return start( rt ); } ); }
//   // editor/main.cpp(エディタ)
//   int main() { return ne::editor::run_editor( desc(), { .build_scene = build_scene, .start = start } ); }
//
// - 開いたら build_scene() でシーンを作り、編集する。編集の間はシーンの時間を進めない(frame_context::advance_scene。動き・物理の段)
// - 再生(タイトルバーの ▶): シーンを文字に残し、start() でプレイする中身を作り、毎フレーム update() / late_update() を呼ぶ。ゲームのパネルに、
//   ゲームが frame_packet に書いたカメラとパラメータで描く(view_pipelines の 1 = ゲームの定義。frame_context::viewport はパネルの大きさ)。
//   ゲームのパネルを押すとゲームが入力を受け、ほかを押すか Shift+F1 で外れる。一時停止は update() を呼ばず、時間を止める。
//   停止(■、もう一度 ▶、ゲームの update() が false)で中身を壊し、シーンを再生する前に戻す(プレイしている間の変更は残らない)。
//   プレイしている間の frame_packet::pipeline_parameters は使わない。編集中のゲームのパネルは、シーンの最初のカメラから見たもの
// - シーンのファイル(editor_game::scene_file): 元のアセットのフォルダ(CMake の ne_deploy_editor( <target> SOURCE_ASSETS assets ) が
//   エディタの隣の editor_project.txt に書く)の下に保存する(ファイルメニューと Ctrl+S。一時ファイルに書いてから置き換える)。開いたとき
//   ファイルがあればそれを読み、無ければ build_scene()。保存してから変わっていれば、ステータスバーと題名に ● を出す。
//   「保存した状態に戻す」(選んでいるタブ)でファイルから読み直す。プレイしている間は保存も戻すもできない。ゲームは app::load_scene() で同じファイルを読む
// - ツール: ヒエラルキー(親子の木。作成・アセット(プレハブ・メッシュ)を配置・名前の変更・削除・ドラッグで親を付け替え)、インスペクタ(editor::inspector_panel。
//   選んだものの値)、クリックで選ぶ(editor::selection_picker)、ギズモ(editor::gizmo)、選んだものの輪郭線(ne.outline)。
//   選んでいるものは editor::selection で分け合う
// - 視点はエディタのカメラ(シーンのエンティティではないので、インスペクタにも保存にも出ない)。初めはシーンの最初のカメラの所から。
//   右ドラッグで向き、W A S D / E Q で移動、Shift で速く、ホイールで速さ
// - 画面: 自分で描くタイトルバー(メニュー・再生のボタン・ギズモの切り替え)、ドッキングのパネル(シーン・ゲーム・ヒエラルキー・
//   インスペクタ・コンソール・アセット。ui::dock_space。配置は %LOCALAPPDATA%\ne\editor_layout.txt に残す)、ステータスバー。
//   シーンのパネルには、その大きさのテクスチャ(app::view_target)に描いた 3D を画像として出す(ギズモ・クリックで選ぶ・視点はその上で
//   だけ。座標と縦横比はパネルのもの)。パネルが見えていなければ 3D を描かない
// - 操作: Tab でギズモの 移動 → 回転 → 大きさ、X でワールド / エンティティの軸(タイトルバーのボタンでも)。ウィンドウを閉じて終わる
// - 音: 起動時に音のデバイスを 1 つ作り(出力のデバイスが無ければ何も鳴らさないデバイス)、音のタブの試聴と、プレイするシーンの app::audio_module
//   (runtime_desc::audio_output)で分け合う。停止で止めるのはゲームのボイスだけ
// - 字は Noto Sans の系統(editor_fonts.h の editor::editor_fonts。ワーカーで読み、読み終わるまでと、無いときは字の無いツール)
// - UI の言語(漢字の字形)と大きさは、使う人の設定(user_settings.h。ランチャーの「設定」で変える)。開いたときに読む

#include "ne/app/application.h"
#include "ne/app/runtime.h"
#include "ne/core/result.h"

#include <functional>
#include <memory>
#include <string>
#include <span>
#include <string_view>

namespace ne::editor
{
    // エディタの定義: スワップチェーンは UI だけ(app::ui_pipeline)、テクスチャに描くビュー 0(シーンのパネル)は editor_pipeline()、
    // 1(ゲームのパネル)はゲームの定義のまま、2・3 はマテリアルの確認・メッシュの確認(editor_pipeline.h の view_pipelines)。
    // 機能の登録はゲームの登録の後に ui_pipeline のもの・マテリアルとメッシュの確認・ne.pick・ne.environment_capture・ne.outline・
    // ne.debug_draw。ほかはゲームのまま(ウィンドウの題も)
    result<app::runtime_desc> editor_runtime_desc( const app::runtime_desc& game );

    // ゲームのレンダーパイプラインの定義に、無ければ足す: ne.pick(after_opaque の最後)、ne.environment_capture(transparent の最後)、
    // ne.outline(output の ne.debug_draw の前)、ne.debug_draw(output の ne.output の前)。足したものの id は editor_ で始まる
    result<std::string> editor_pipeline( std::string_view game_pipeline );

    // ゲームのシーンの作り方とプレイのしかた(関数の名前をそのまま渡せる)
    struct editor_game
    {
        std::function<result<void>( app::runtime& )> build_scene;                                  // 初めのシーンを作る関数
        std::function<result<std::unique_ptr<app::application>>( app::runtime& )> start;          // 今のシーンでプレイを始める関数(アプリを作って返す)
        // シーンのファイル(元のアセットのフォルダからのパス。例 "scenes/main.nscene"。空なら保存しない。文字は run_editor() の間生かす)
        std::string_view scene_file;
        // UI のファイル(同じく。例 "ui/main.nui")。UI のワークスペースに入ったとき、UI を何も開いていなければ開く
        // (<stylesheet src> の .nss も)。空なら開かない
        std::string_view ui_file;
        // ゲームが対応する言語(BCP 47。最初が頼りの言語)。UI のプレビューの言語の選択肢と、assets/strings/<言語>.ntxt を読むのに使う
        std::span<const std::string_view> languages;
    };

    // エディタを動かす。戻り値は app::run() と同じ(起動の失敗は 1)
    int run_editor( const app::runtime_desc& game, const editor_game& entry );
}
