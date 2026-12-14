// {{name}} のエディタ: 同じゲームを、編集する画面(ヒエラルキー・インスペクタ・ギズモ・再生)で開く

#include "game.h"

#include "ne/editor/editor_app.h"
#include "ne/rhi/agility_sdk.h"

NE_AGILITY_SDK_EXPORTS()

int main()
{
    return ne::editor::run_editor( game::runtime_desc(), { .start = game::start,
                                                           .scene_file = game::scene_file,
                                                           .ui_file = game::ui_file,
                                                           .languages = game::languages } );
}
