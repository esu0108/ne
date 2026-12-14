#pragma once

// .gltf が参照する外のファイル(buffers と images の URI)と、画像の URI の書き換え。モデルの取り込み(ne/cook/model_folder.h)が使う。
//
// - URI は % から戻した相対パス('/' で区切る)。data:(中に埋め込んだもの)と bufferView から読む画像は外のファイルではないので除く
// - 読めない JSON は空(.gltf の書き間違いは変換が知らせる)

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ne::asset
{
    // buffers と images の URI(重なりは 1 つ。buffers が先)
    std::vector<std::string> gltf_dependencies( std::string_view json );
    // glTF の JSON から、images の URI だけを取り出す(埋め込みの data: は除く)
    std::vector<std::string> gltf_images( std::string_view json );
    // glTF の JSON から、buffers の URI だけを取り出す(埋め込みの data: は除く)
    std::vector<std::string> gltf_buffers( std::string_view json );

    // .gltf のフォルダの中を指す相対パス(.. ・絶対パス・スキーム・\ ・空の区切りが無い)
    bool is_inside_relative( std::string_view uri ) noexcept;

    // images[ i ] の URI を uris[ i ](相対パス。% にして書く)にする(空なら変えない)。bufferView・mimeType は消す(外のファイルを読む)。
    // ほかはそのまま(書き方は整える)。読めない JSON は nullopt
    std::optional<std::string> set_gltf_image_uris( std::string_view json, std::span<const std::string> uris );
}
