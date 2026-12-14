#pragma once

#include "model_data.h"

#include "ne/core/result.h"

#include <filesystem>
#include <vector>

namespace ne::cook
{
    // FBX(バイナリ・アスキー)を読み込み、1 つのメッシュにする(ufbx を使う。import_model() から呼ぶ)。
    // 座標は右手系・Y 上・メートルに直す(scale はさらに掛ける)。ここではメッシュのマテリアルの範囲ごとに1つのサブメッシュ
    // (マテリアルごとにまとめるのは import_model())。
    // UV は V を反転する(FBX は左下が原点)。法線が無ければ ufbx が作る。接線が無ければ UV から求める。
    //
    // スキン(最初の1つ)があれば glTF と同じく、そのスキンを使うメッシュだけを読み(ノード変換は焼き込まない)、
    // スケルトンとアニメーション(アニメーションのスタックごとに1つ)も読む。光とノードのアニメーションは読まない(警告を出す)。
    // マテリアルはスロットと名前だけ
    result<model_data> import_fbx( const std::filesystem::path& path, const model_import_options& options );

    // マテリアルの値・テクスチャと画像(取り込みだけ。ne/cook/model_folder.h)。埋め込みの画像の名前はファイルの名前
    result<model_materials> read_fbx_materials( const std::filesystem::path& path );
}
