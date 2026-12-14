#pragma once

// モデル(.gltf・.glb・.fbx)の取り込みと、モデルのフォルダ(エディタの取り込みと ne_cook --import が使う)。
//
//   auto imported = cook::import_model( source_root, "models", "D:/download/plaza.gltf" );
//   // models/plaza/plaza.gltf(と .bin)、models/plaza/Textures/*.png、models/plaza/Materials/*.nmat(どれもメタファイル付き)
//
// import_model():
// - <folder>/<名前>/ を作り(あれば "<名前> (2)" …)、モデルと .bin をコピーする(.bin は .gltf からの相対の場所のまま。フォルダの外を指すなら失敗)
// - 画像は Textures/ に置く: 外の画像はコピー、埋め込み(data:・bufferView)は書き出す。.gltf は画像の URI を Textures/ に書き換える。
//   .glb・.fbx は中身を変えない(埋め込みの画像は続く update_model_folder() が書き出す。FBX の外の画像はコピーする)
// - 続けて update_model_folder()。コピーした画像でマテリアルが使わないもの(AO だけの画像など)もテクスチャのアセットにする(用途は既定)。
//   途中で失敗したら、作ったフォルダを消す
//
// update_model_folder(): 置いてあるモデルの隣に、足りないものを足す(取り込み直しにも使う)。すでにあるものは変えない。
//   エディタは変換の前に呼ぶ(asset_cooker。手で置いたモデルも)。ビルドの変換(cook)は元ファイルを書かないので呼ばない
//   (メタファイルに material.<名前> が無ければ既定のマテリアルにし、警告する)
// - モデルのメタファイルが無ければ作る
// - マテリアルごとに Materials/<名前>.nmat(値とテクスチャの GUID)を書き、モデルのメタファイルに material.<名前> = GUID を書く。
//   書いてある名前はそのまま(.nmat も書かない)。名前はマテリアルの名前(無ければ material_<番号>、重なれば _2 …。= と # は _)
// - マテリアルが使う画像はテクスチャのアセット: 元ファイルの置き場の中の画像はそのまま、外の画像と埋め込みは Textures/ に置く
//   (同じ名前のファイルがあれば使う)。メタファイルが無ければ、最初に使ったときの用途で書く(違う用途にも使っていれば警告)
// - ORM は metallic-roughness の画像 1 枚(AO が別の画像なら AO は使わない。AO だけなら ORM は無し。どちらも警告)
// - 見つからない・読めない形式の画像のテクスチャは無し(警告)
// - マテリアルの値とテクスチャにできなかったもの(glTF のシーンとクリアコートの両方、テクスチャごとに違う UV の変換、FBX の別々の
//   粗さと金属度の画像など)は、そのマテリアルの .nmat を書くときに warnings に足す(「<モデル>: マテリアル <キー>: <理由>」)。
//   ログには書かない(取り込みを呼んだ側が知らせる)
// - 途中で失敗したら、それまでに書いたものを消す

#include "ne/asset/asset_database.h"
#include "ne/core/result.h"

#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ne::cook
{
    struct model_folder_changes
    {
        std::string model;                         // モデルの名前(元ファイルのフォルダからの名前)
        std::vector<std::string> files;            // 新しく置いた元ファイル(取り込みならモデルが先頭。.bin・画像・.nmat)
        std::vector<asset::asset_entry> entries;   // 新しく書いたメタファイルの項目(path は空: 変換待ち)
        std::vector<std::filesystem::path> used;   // 読んだ外のファイル(取り込む元のモデル・.bin・画像)
        std::vector<std::string> warnings;         // 知らせること(ログには書いていない)
    };

    // 外の file を source_root の下の folder("" はルート)へ取り込む
    result<model_folder_changes> import_model( const std::filesystem::path& source_root, std::string_view folder, const std::filesystem::path& file );

    // source_root の中のモデル model(元ファイルの置き場からの名前)のフォルダに足りないものを足す
    result<model_folder_changes> update_model_folder( const std::filesystem::path& source_root, std::string_view model );

    // material.<名前> のキーにするマテリアルの名前(ファイルの並び。無ければ material_<番号>、重なれば _2 …。= と # と制御文字は _、
    // 前後の空白は除く)
    std::vector<std::string> material_keys( std::span<const std::string> names );
}
