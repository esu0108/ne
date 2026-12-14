#pragma once

// {{name}} のゲーム。ゲームの実行ファイル(src/main.cpp)とエディタ(editor/main.cpp)が同じものを使う。

#include "ne/app/application.h"
#include "ne/app/runtime.h"

#include <memory>
#include <string_view>

namespace game
{
    // シーンのファイル(assets/ からのパス)。ゲームが始めに読み、エディタが開いて編集・保存する
    inline constexpr std::string_view scene_file = "scenes/main.nscene";
    // 画面の UI(同じく。見た目は中の <stylesheet> の main.nss)。エディタの UI のワークスペースで開いて直す
    inline constexpr std::string_view ui_file = "ui/main.nui";
    // ゲームが対応する言語(作ったときに選んだもの。project.nproj にも残っている。最初が頼りの言語)。UI の文字は
    // assets/strings/<言語>.ntxt(main.nui の "@キー" を訳す)。エディタの UI のワークスペースの言語のメニューもこれ
    inline constexpr std::string_view languages[] = { {{language_strings}} };

    // ウィンドウ・描き方・モジュール
    ne::app::runtime_desc runtime_desc();

    // 今のシーンでプレイを始める(使うエンティティは作らずにシーンから探す。エディタの再生でも同じものを使う)
    ne::result<std::unique_ptr<ne::app::application>> start( ne::app::runtime& rt );
}
