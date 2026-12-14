#pragma once

// 変換済みのランタイム設定(ne/asset/runtime_settings_file.h)を読む。ゲームが起動するときに使う。
//
//     auto pipeline = ne::app::load_runtime_pipeline();   // 変換済みのアセット(<実行ファイルのフォルダ>/assets)
//     desc.pipeline = pipeline ? std::move( pipeline ).value() : std::string( ne::app::standard_pipeline );
//
// 動き出してからは runtime のアセットの一覧から読む(read_runtime_settings( rt.assets() )。app::game_input::create( rt ) が使う)

#include "ne/asset/runtime_settings_file.h"
#include "ne/core/result.h"

#include <filesystem>
#include <string>

namespace ne::asset
{
    class asset_database;
}

namespace ne::app
{
    // assets_directory が空なら <実行ファイルのフォルダ>/assets
    result<asset::runtime_settings> load_runtime_settings( const std::filesystem::path& assets_directory = {} );
    // 読み込んだアセットの一覧(runtime::assets())から。設定のアセットが無い・読めなければエラー
    result<asset::runtime_settings> read_runtime_settings( const asset::asset_database& database );
    // ランタイム設定の pipeline の定義(変換済みの .nrp)。設定・パイプラインが無い・読めなければエラー
    result<std::string> load_runtime_pipeline( const std::filesystem::path& assets_directory = {} );
}
