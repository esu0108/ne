#pragma once

#include "model_data.h"

#include "ne/core/result.h"

#include <filesystem>
#include <vector>

namespace ne::cook
{
    // glTF(.gltf / .glb)を読み込み(import_model() から呼ぶ。三角形が無いときの失敗と既定のマテリアルはそちらが決める)、シーンのノード変換を焼き込んだ1つのメッシュにする。
    // ここではプリミティブごとに1つのサブメッシュ(マテリアルごとにまとめるのは import_model())。
    //
    // スキン(最初の1つ)があれば、スキンのあるメッシュだけを読み(ノード変換は焼き込まない。glTF の決まり)、
    // スケルトンとアニメーションも読む。スキンのあるファイルのスキンの無いメッシュは読み飛ばす(警告を出す)。
    // 光とノードのアニメーションは読まない(警告を出す)。マテリアルはスロットと名前、UV の変換(KHR_texture_transform)だけ
    result<model_data> import_gltf( const std::filesystem::path& path, const model_import_options& options );

    // マテリアルの値・テクスチャと画像(取り込みだけ。ne/cook/model_folder.h)
    result<model_materials> read_gltf_materials( const std::filesystem::path& path );

    // glTF が参照する外部のバッファ(.bin)。変更検出に使う(画像はマテリアルの .nmat が参照するテクスチャ)
    result<std::vector<std::filesystem::path>> gltf_dependencies( const std::filesystem::path& path );
}
