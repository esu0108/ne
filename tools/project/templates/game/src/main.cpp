// {{name}} のゲームの実行ファイル(エディタのコードは入らない)

#include "game.h"

#include "ne/app/scene_loading.h"
#include "ne/rhi/agility_sdk.h"

#include <format>

NE_AGILITY_SDK_EXPORTS()

int main()
{
    return ne::app::run( game::runtime_desc(), []( ne::app::runtime& rt ) -> ne::result<std::unique_ptr<ne::app::application>> {
        // シーンのファイル(エディタで編集・保存したもの)を読んでプレイを始める
        auto loaded = ne::app::load_scene( rt, game::scene_file );
        if( !loaded )
        {
            return loaded.error();
        }
        if( loaded.value() == ne::app::scene_load::missing )
        {
            return ne::make_error( std::format( "シーンのファイルがありません: assets/{}", game::scene_file ) );
        }
        return game::start( rt );
    } );
}
