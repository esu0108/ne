#pragma once

// シーンのファイル(.nscene。cook は文字のままコピーする)を読んで、今のシーンに作る。ゲームの始めに使う。
//
//   auto loaded = ne::app::load_scene( rt, "scenes/main.nscene" );   // 元ファイルの assets/ からのパス
//   if( !loaded ) return loaded.error();                                 // 壊れている
//   if( loaded.value() == ne::app::scene_load::missing ) build_scene( rt );   // 無ければコードで作る
//
// - 読むのは同期(シーンの文字は小さい)。メッシュなどのアセットは、いつもどおり読み込みが終わってから描かれる
// - 知らないコンポーネントなど飛ばしたものはログに出す(warning)

#include "ne/app/runtime.h"
#include "ne/core/result.h"

#include <string_view>

namespace ne::app
{
    enum class scene_load : u8
    {
        loaded,    // 読んで作った
        missing,   // そのアセットが無い(アセットの一覧に無い)
    };

    result<scene_load> load_scene( runtime& rt, std::string_view source );
}
