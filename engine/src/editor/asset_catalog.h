#pragma once

// アセットのパネルが見せる一覧(画面に依存しない): 元ファイルのフォルダの木と、フォルダごとのアセット(名前の順)。
//
// - 項目の path が空なら変換待ち(作った・取り込んだばかり。エディタが変換したら asset_cooker の項目で置き換える)
// - アセットの項目はこの一覧が持つ(asset_database の分も初めにコピーする)。find() などが返すポインタは、その項目を外すまで変わらない
//   (名前を変える・動かすと、前の名前の項目は外れて新しい名前の項目になる)
// - フォルダ: ルートは ""。項目を足すと先祖のフォルダもつなぐ。空のフォルダも持てる(add_folder())
// - 変えるたびに revision() が進む(パネルは変わったときだけ並びを作り直す)

#include "asset_files.h"
#include "ne/asset/asset_database.h"
#include "ne/core/types.h"

#include <map>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ne::editor
{
    class asset_catalog final
    {
    public:
        struct folder
        {
            std::set<std::string, std::less<>> children;      // 子フォルダ(パス)
            std::vector<const asset::asset_entry*> entries;   // 中のアセット(名前の順。英字は大文字と小文字を区別しない)
        };

        asset_catalog();
        explicit asset_catalog( const asset::asset_database* database );

        const asset::asset_entry* find( std::string_view source ) const;
        const asset::asset_entry* find_id( const guid& id ) const;   // GUID で(表で引く。無ければ null)
        std::vector<const asset::asset_entry*> entries_of( std::string_view type ) const;   // その種類のもの(元ファイルの名前の順)
        // 足す(同じ名前があれば中身を置き換える)
        const asset::asset_entry& add( asset::asset_entry entry );
        bool remove( std::string_view source );
        // 動いた元ファイル(asset_files の結果)を新しい名前へ。一覧に無いもの(glTF の .bin など)は飛ばす
        void apply( const asset_moves& moves );

        void add_folder( std::string_view path );
        // フォルダとその下(中のアセットも)を外す
        void remove_folder( std::string_view path );
        // フォルダの名前が変わった: from の下の空のフォルダも to の下へ(中のアセットは moves で動かす)
        void move_folder( std::string_view from, std::string_view to, const asset_moves& moves );

        bool has_folder( std::string_view path ) const;
        const folder* find_folder( std::string_view path ) const;
        const std::map<std::string, folder, std::less<>>& folders() const noexcept { return m_folders; }   // パスの順
        bool empty() const noexcept;                                    // アセットも子フォルダも無い
        std::vector<std::string> types() const;                         // ある種類(名前の順)
        std::vector<const asset::asset_entry*> entries_inside( std::string_view path ) const;   // フォルダとその下のアセット

        u64 revision() const noexcept { return m_revision; }

    private:
        folder& ensure_folder( std::string_view path );   // 先祖もつなぐ
        void unlink( const asset::asset_entry& entry );   // フォルダの並びと GUID の表から外す

        std::map<std::string, asset::asset_entry, std::less<>> m_entries;   // 元ファイルの名前 → 項目
        std::unordered_map<guid, const asset::asset_entry*> m_by_id;        // GUID → 項目(m_entries と一緒に変える)
        std::map<std::string, folder, std::less<>> m_folders;
        u64 m_revision = 1;
    };
}
