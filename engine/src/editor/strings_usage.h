#pragma once

// プロジェクトで使っている文字の表のキー(ローカライズの表が「未使用」「表に無い」と使っている所を出す)。
//
//   strings_usage usage( source_assets, code_folders, &jobs );
//   usage.request();                    // 調べ直しを頼む(ジョブで。フォルダをたどって変わったファイルだけ読む)
//   if( usage.receive() ) …             // 毎フレーム: 終わっていれば取り込む(変わったら true)
//   usage.uses( "hud.stop" );           // 使っている所(ファイルと行)
//
// - .nui: 元のアセットのすべての .nui の文字の要素のうち "@キー"(ui::localized_key()。プレビューの訳と同じ決まり)
// - C++: code_folders のコード(asset::code_files())のメンバーの呼び出し .text( "キー" ) と .format( "キー"(-> も。app::ui_strings
//   の呼び方)。字の形で探すので、変数で渡したキーは分からない。set_text( や std::format( は数えない
// - 調べるたびにファイルを一覧し、時刻が変わったもの・新しいものだけを読み直す(asset_reference_index と同じ)。.nui の書き間違いは
//   ログに出さない(プレビューが出す)
// - 一覧と読み直しはジョブ(UI のスレッドを止めない)。結果は receive() で、頼んだ次のフレーム以降に入る。jobs が無ければ
//   request() の中で調べる(入るのは同じく receive())
// - エディタが 1 つ持つ(document_support)。ローカライズのタブが見えている間だけ request() する

#include "ne/core/string_map.h"
#include "ne/core/types.h"
#include "ne/job/job.h"

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ne::editor
{
    struct string_key_use
    {
        std::filesystem::path file;
        u32 line = 0;
        friend bool operator==( const string_key_use&, const string_key_use& ) = default;
    };

    // 文字から見つけたキーと行(テスト用にも)
    std::vector<std::pair<std::string, u32>> markup_string_keys( std::string_view text );
    std::vector<std::pair<std::string, u32>> code_string_keys( std::string_view text );

    class strings_usage final : non_copyable
    {
    public:
        strings_usage( std::filesystem::path assets, std::vector<std::filesystem::path> code_folders, job::scheduler* jobs = nullptr );
        ~strings_usage();   // 調べている途中なら終わるのを待つ
        strings_usage( strings_usage&& ) = delete;
        strings_usage& operator=( strings_usage&& ) = delete;

        void request();         // 調べ直しを頼む(調べている途中なら何もしない)
        bool receive();         // 調べ終えていれば取り込む(変わったら true。version() が進む)
        void wait();            // 調べている途中なら終わるのを待つ(取り込みは receive())
        bool refresh();         // その場で調べ直して取り込む(頼んだものがあれば先に。変わったら true)
        bool scanning() const noexcept { return m_scan != nullptr; }

        bool used( std::string_view key ) const;
        std::span<const string_key_use> uses( std::string_view key ) const;   // ファイルと行の順
        std::vector<std::string> keys() const;                                 // 使っているキー(名前の順)
        u64 version() const noexcept { return m_version; }                    // 変わるたびに増える

    private:
        struct entry
        {
            std::filesystem::file_time_type time{};
            std::vector<std::pair<std::string, u32>> keys;
        };

        struct scan_task;   // ジョブ: ファイルを一覧し、変わったものを読む

        void rebuild();

        std::filesystem::path m_assets;
        std::vector<std::filesystem::path> m_code_folders;
        job::scheduler* m_jobs;
        std::unique_ptr<scan_task> m_scan;   // 調べている途中(終われば receive() で取り込む)
        std::map<std::filesystem::path, entry> m_entries;
        string_map<std::vector<string_key_use>> m_uses;
        u64 m_version = 0;
    };
}
