#pragma once

// .nui の <stylesheet src> の索引(asset_operations が持ち、asset_files が元ファイルを動かした後に使う)。
//
// - .nui ごとに更新の時刻と、src を解いた .nss の名前(アセットの名前)を覚える。調べるたびにフォルダを一覧し、時刻が変わったもの・
//   新しいものだけを読み直す(ファイルを開くのはそれだけ)
// - moved(): 動いた .nui の覚えを新しい名前へ移す(名前を変えても更新の時刻は変わらないので、読み直さない)
// - referencing(): moves の後に直す .nui(今の名前): 自分が動いたものと、動いた .nss を指すもの
// - update(): 書き換えた .nui を覚え直す

#include "asset_path.h"

#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace ne::editor
{
    class stylesheet_index final
    {
    public:
        explicit stylesheet_index( std::filesystem::path source_root );

        void moved( const asset_moves& moves );
        std::vector<std::string> referencing( const asset_moves& moves );
        void update( std::string_view markup );

        std::size_t reads() const noexcept { return m_reads; }   // 読んだ .nui の数(調べる用)

    private:
        struct entry
        {
            std::filesystem::file_time_type time{};
            std::vector<std::string> targets;   // src を解いた .nss(アセットの名前)
        };

        void refresh();
        entry read( std::string_view markup ) ;

        std::filesystem::path m_root;
        std::map<std::string, entry, std::less<>> m_entries;
        std::size_t m_reads = 0;
    };
}
