#pragma once

// エディタの隣の editor_project.txt(CMake の ne_deploy_editor() が書く。1 行に「キー=値」)
//   source_assets=<元のアセットのフォルダ>   エディタがシーンを保存し、アセットのパネルが見る所(SOURCE_ASSETS)
//   code=<コードのフォルダ>                  アセットの名前を変えた・動かしたとき、古い名前を探すコード(CODE。何行でも)

#include <filesystem>
#include <vector>

namespace ne::editor
{
    struct editor_project
    {
        std::filesystem::path source_assets;              // 無ければ空
        std::vector<std::filesystem::path> code_folders;
    };

    // ファイルが無ければ空。知らないキーは読み飛ばす
    editor_project read_editor_project( const std::filesystem::path& file );
}
