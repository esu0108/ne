#pragma once

// アセットの操作の元に戻す・やり直す(アセットのパネルを最後に押していたとき、Ctrl+Z と編集メニューが使う)。
//
// - 1 つの操作は変化の並び(asset_record::changes。まとめて削除・移動したものは 1 つの操作)。変化は 3 つの形:
//     asset_relocation : 名前を変えた・動かした(元ファイルかフォルダ)。戻すと逆向きに動かす
//     asset_presence   : 作った(created)か削除した。無くす向きは退避のフォルダへ動かし、ある向きは退避から戻す
//                        (作ったものを戻すのと、削除をやり直すのは同じ「退避」)
//     asset_content    : 元ファイルの中身を書き換えた。戻すと前の中身を、やり直すと後の中身を書く(変換し直す)
// - 戻す・やり直すは apply が行う(asset_operations。できなければ false で、履歴の位置は動かない)
// - 新しい操作を残すとやり直しの分を捨て、limit を超えた古い操作も捨てる。捨てるときに discard(退避した分を本当に消す)

#include "edit_history.h"

#include "ne/asset/asset_database.h"
#include "ne/core/types.h"

#include <cstddef>
#include <deque>
#include <functional>
#include <string>
#include <variant>
#include <vector>

namespace ne::editor
{
    struct asset_relocation
    {
        bool folder = false;
        std::string from;   // 前の名前
        std::string to;     // 後の名前
    };

    struct asset_presence
    {
        bool folder = false;
        bool created = false;                      // 作った(戻すと退避)。false なら削除した(戻すと退避から戻す)
        std::vector<std::string> paths;            // 元ファイルかフォルダ(元ファイルの置き場からの相対)
        std::vector<asset::asset_entry> entries;   // 戻すときに一覧へ足す項目(退避するときにコピー直す)
        std::vector<std::string> folders;          // 中のフォルダ(空のものも戻す。同じく)
        u64 slot = 0;                              // 退避のフォルダの番号
    };

    struct asset_content
    {
        std::string path;     // 元ファイル(元ファイルの置き場からの相対)
        std::string before;   // 書き換える前の中身
        std::string after;    // 書き換えた後の中身
    };

    using asset_change = std::variant<asset_relocation, asset_presence, asset_content>;

    struct asset_record
    {
        std::string name;                    // 編集メニューに出す
        std::vector<asset_change> changes;   // 戻すときは後ろから
    };

    class asset_history final : public edit_history
    {
    public:
        static constexpr std::size_t default_limit = 100;
        using apply_function = std::function<bool( asset_record& record, bool undo )>;   // 退避するときに一覧の項目をコピー直す
        using discard_function = std::function<void( const asset_record& record )>;

        asset_history( apply_function apply, discard_function discard, std::size_t limit = default_limit );
        ~asset_history() override;
        asset_history( const asset_history& ) = delete;
        asset_history& operator=( const asset_history& ) = delete;

        void record( asset_record next );
        void clear();   // すべて捨てる

        void update( bool ) override {}
        void commit() override {}
        bool can_undo() const override { return m_position > 0; }
        bool can_redo() const override { return m_position < m_records.size(); }
        std::string undo_name() const override { return can_undo() ? m_records[ m_position - 1 ].name : std::string(); }
        std::string redo_name() const override { return can_redo() ? m_records[ m_position ].name : std::string(); }
        void undo() override;
        void redo() override;

        std::size_t size() const noexcept { return m_records.size(); }

    private:
        apply_function m_apply;
        discard_function m_discard;
        std::size_t m_limit;
        std::deque<asset_record> m_records;
        std::size_t m_position = 0;   // ここより前は済んでいる
    };
}
