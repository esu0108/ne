#pragma once

// モデルのファイル(glTF・FBX)を拡張子で読み分ける(src だけが読む)

#include "model_data.h"

#include "ne/core/result.h"

#include <filesystem>
#include <string_view>
#include <vector>

namespace ne::cook
{
    // 1 つのメッシュにする(ノードのトランスフォームを焼き込み、同じマテリアルは 1 つのサブメッシュ、マテリアルのスロットは使うものだけ)。
    // マテリアルはスロットと名前だけ(値とテクスチャは読まない。cook が使う)
    result<model_data> import_model( const std::filesystem::path& path, const model_import_options& options );

    // マテリアルの値・テクスチャと画像(取り込みだけ。ne/cook/model_folder.h)。使えなかったものはマテリアルごとの warnings(ログには書かない)
    result<model_materials> read_model_materials( const std::filesystem::path& path );

    // モデルが参照する外部のバッファ(glTF の .bin。FBX は無し)。変更検出に使う
    result<std::vector<std::filesystem::path>> model_dependencies( const std::filesystem::path& path );
}
