#pragma once

// ソースに埋め込んだ組み込みのスタイルシートを探す(テスト用)。
// 組み込みのシートは raw 文字列 R"nss( … )nss" で書く決まり。ここでソースを読んで集めるので、登録の一覧を持たなくても
// 足したシートは自動でテストに入る。nss らしい中身を別の区切りの raw 文字列で書いた物は misnamed に入れる(足し忘れを防ぐ)。
// 使うのは builtin_style_sheets_tests(runtime: エンジン・ランチャー、editor: エディタ)。

#include <filesystem>
#include <string>
#include <vector>

namespace ne::test
{
    struct embedded_style_sheet
    {
        std::string where;   // 「ファイル:行」
        std::string text;    // R"nss( と )nss" の間
    };

    struct embedded_style_sheet_scan
    {
        std::vector<embedded_style_sheet> sheets;
        std::vector<std::string> misnamed;   // nss らしいのに R"nss( でない raw 文字列(「ファイル:行」)
        std::size_t files = 0;               // 読んだソースの数
    };

    // folder の下(子のフォルダも)の .cpp と .h を読んで集める
    embedded_style_sheet_scan scan_embedded_style_sheets( const std::filesystem::path& folder );

    // folder の下の .nss のファイル
    std::vector<std::filesystem::path> style_sheet_files( const std::filesystem::path& folder );
}
