#pragma once

// 外のファイルをアセットの元ファイルとして取り込む(ファイルシステムの操作だけ。一覧と元に戻すは asset_operations)。
// アセットのパネルの「インポート…」と、エクスプローラーから落としたファイルが使う。
//
//   auto imported = import_asset_file( source_root, "textures", "D:/download/brick.png" );   // assets/textures/brick.png(.nmeta)
//
// - 変換できる元ファイル(ne/asset/source_types.h)だけ。コピーして、新しいメタファイル(新しい GUID)を書く。
//   元のメタファイルはコピーしない(同じ GUID が 2 つにならないように)
// - 名前: 行き先に同じ名前(かそのメタファイル)があれば "brick (2).png"、"brick (3).png" …
// - モデル(.gltf・.glb・.fbx)は cook::import_model(): <folder>/<名前>/ にモデル・.bin・Textures/・Materials/ を作る
//   (ne/cook/model_folder.h。失敗の code は unknown で、message は理由)
// - 途中で失敗したら、コピーした分を消す
// - 失敗: asset_files と同じ形(code が asset_file_error、message は対象の名前)
// - 変換はしない(エディタは asset_operations の cook で頼む。変換するまでゲームからは find_asset() で引けない)

#include "ne/asset/asset_database.h"
#include "ne/core/result.h"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace ne::editor
{
    struct imported_asset
    {
        asset::asset_entry entry;          // 一覧に足す項目(元ファイル)
        std::vector<asset::asset_entry> created;   // 一緒に作ったもの(モデルのテクスチャ・マテリアル)
        std::vector<std::string> warnings;          // 取り込めたが知らせること
        std::vector<std::string> files;    // コピーしたもの(元ファイルの置き場からの相対。元ファイルが先頭。メタファイルは元ファイルと一緒に動く)
        std::vector<std::filesystem::path> dependencies;   // 使った外のファイル(取り込む元の場所)
    };

    // file を source_root の下の folder("" はルート)へ取り込む
    result<imported_asset> import_asset_file( const std::filesystem::path& source_root, std::string_view folder, const std::filesystem::path& file );
}
