#pragma once

// 保存していない文字の表(.ntxt)の文字。ローカライズのタブ(strings_document)が書き、UI のプレビュー(ui_preview)が
// ファイルの代わりに読む(打つとすぐ訳が替わる)。document_support が 1 つ持ち、どちらよりも長く生かす。
// パスは lexically_normal() で比べる。version() は中身が変わるたびに増える

#include "ne/core/types.h"

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace ne::editor
{
    class strings_drafts final : non_copyable
    {
    public:
        void set( const std::filesystem::path& file, std::string text );   // 同じ文字なら何もしない
        void erase( const std::filesystem::path& file );
        const std::string* find( const std::filesystem::path& file ) const noexcept;
        std::vector<std::filesystem::path> files_in( const std::filesystem::path& folder ) const;   // その中のもの(並べて)
        u64 version() const noexcept { return m_version; }

    private:
        std::vector<std::pair<std::filesystem::path, std::string>> m_texts;
        u64 m_version = 0;
    };
}
