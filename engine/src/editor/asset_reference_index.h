#pragma once

// ゲームのコードの中のアセットの名前の索引(editor_workspace が持ち、アセットの名前を変えた・動かした後に使う)。
//
// - コードのファイルごとに更新の時刻と、見つけた名前(ne/asset/asset_references.h)を覚える。調べるたびにフォルダを一覧し、
//   時刻が変わったもの・新しいものだけを読み直す(stylesheet_index と同じ)
// - コードはアセットの置き場の外なので、アセットが動いても覚えを移すものは無い

#include "ne/asset/asset_references.h"

#include <filesystem>
#include <map>
#include <vector>

namespace ne::editor
{
    class asset_reference_index final
    {
    public:
        explicit asset_reference_index( std::vector<std::filesystem::path> folders );

        // 今のコードの中の名前(ファイルの名前の順。find_asset_references() と同じ)
        std::vector<asset::asset_reference> references();

        std::size_t reads() const noexcept { return m_reads; }   // 読んだファイルの数(調べる用)

    private:
        struct entry
        {
            std::filesystem::file_time_type time{};
            std::vector<asset::asset_name_in_text> names;
        };

        void refresh();

        std::vector<std::filesystem::path> m_folders;
        std::map<std::filesystem::path, entry> m_entries;
        std::size_t m_reads = 0;
    };
}
