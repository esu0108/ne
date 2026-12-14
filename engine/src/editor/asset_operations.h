#pragma once

// アセットのパネルの操作(画面に依存しない): 元ファイルを作る・取り込む・名前を変える・動かす・削除する、フォルダを作る・名前を変える・削除する。
//
//   タブを確認する → asset_files でファイルを変える → asset_catalog に映す → 履歴に残す → ログ(テキストはエディタのテキストの表)
//
// - できなければログに出して空(か false)。できたら次に選ぶもの(元ファイルかフォルダの名前)を返す
// - エディタ(開いているタブ)とは asset_workspace でつなぐ(無ければタブは無いものとする):
//   削除は確認しない(元に戻せる): 開いているタブを release() で閉じてから(未保存の変更は捨てる。閉じられないものがあれば断る)、
//   退避のフォルダへ動かす。名前の変更・移動(と、その元に戻す)は、開いているタブが付いていけないもの(pinned())なら断り、
//   動かしたら moved() で知らせる(開いているタブが新しい名前に付いていく)
// - 退避のフォルダ: trash_root/<起動ごとの名前>/<番号>。起動ごとのフォルダには .lock を開いたまま置き、作るときに、ほかのフォルダのうち
//   .lock を消せたもの(所有者のエディタはもういない)を消す(Windows では開いているファイルは消せないので、使っているエディタのものは残る)。
//   退避した分は、履歴から捨てたとき・このオブジェクトを壊すとき(エディタを閉じるとき)に本当に消す。trash_root が空なら削除できない
// - 作った・取り込んだ・設定を変えた元ファイルは cook で知らせる(エディタがその場で変換する)
// - 元に戻す・やり直すは history()(asset_history)。戻したら restored で知らせる(パネルが選ぶ)
// - 元ファイルの名前で引いているもの(ゲームのコードの find_asset() など)は書き換えない(動かすたびにログで知らせる)

#include "asset_catalog.h"
#include "asset_history.h"
#include "new_asset.h"
#include "stylesheet_index.h"

#include "ne/asset/texture_format.h"
#include "ne/editor/text_catalog.h"

#include <filesystem>
#include <fstream>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ne::editor
{
    // 元に戻す・やり直すの後にパネルが見せるもの
    struct asset_focus
    {
        std::string path;     // select なら戻ってきたもの(元ファイルかフォルダ)、でなければ無くなったものの置き場
        bool folder = false;  // path がフォルダ
        bool select = true;   // path を選ぶ(セルならその置き場へ移る)。false なら path のフォルダを見せるだけ
    };

    // アセットの操作から見たエディタの開いているタブ
    class asset_workspace
    {
    public:
        virtual ~asset_workspace() = default;
        virtual bool pinned( const std::filesystem::path& file ) const = 0;   // 開いているタブが動かすファイルに付いていけない
        virtual bool release( const std::filesystem::path& file ) = 0;        // 開いているタブを確認せずに閉じる(開いていない・閉じたら true)
        virtual void moved( const asset_moves& moves ) = 0;                   // 元ファイルが動いた(名前の変更・移動と、その元に戻す・やり直す)
    };

    struct asset_operations_context
    {
        asset_catalog& catalog;
        const text_catalog& texts;
        std::filesystem::path source_root;          // 空なら何も変えない
        std::filesystem::path trash_root;           // 退避のフォルダ(空なら削除できない)
        asset_workspace* workspace = nullptr;       // 無ければ開いているタブは無いものとする
        std::function<void( const asset_focus& )> restored;   // 元に戻した・やり直した(パネルが選ぶ)
        std::function<void( std::string_view )> cook;         // 変換してほしい元ファイル(作った・取り込んだ・設定を変えた。asset_cooker)
    };

    class asset_operations final : non_copyable
    {
    public:
        explicit asset_operations( asset_operations_context context );
        ~asset_operations();
        asset_operations( asset_operations&& ) = delete;
        asset_operations& operator=( asset_operations&& ) = delete;

        bool editable() const noexcept { return !m_source_root.empty(); }
        bool removable() const noexcept { return editable() && !m_trash.empty(); }
        const std::filesystem::path& source_root() const noexcept { return m_source_root; }
        const std::filesystem::path& trash_folder() const noexcept { return m_trash; }   // この起動の退避のフォルダ(無ければ空)
        edit_history& history() noexcept { return m_history; }

        // 作った元ファイル(初めのもの。.nui と .nss なら .nui)
        std::optional<std::string> create( std::string_view folder, const new_asset_kind& kind );
        // 外のファイルを folder へ取り込む(asset_import.h。1 つの操作で、元に戻すも 1 回)。取り込めないものはログに出して飛ばす
        // (一緒に選んだ .gltf の外のファイルは黙って飛ばす)。取り込んだ元ファイル
        std::vector<std::string> import_files( std::string_view folder, std::span<const std::filesystem::path> files );
        // 作った中身(ランタイム設定など)を元ファイルに書き、変換を頼む。無ければ作り(メタファイルも。1 つの操作で、元に戻すと退避)、
        // あれば中身を置き換える(GUID はそのまま。1 つの操作で、元に戻すと前の中身)。undo_name は操作の名前(空なら作成・書き換え)。
        // 書けたら true
        bool write_file( std::string_view source, std::string_view contents, std::string_view undo_name = {} );
        // 画像のテクスチャの用途(メタファイルの usage。base_color・normal・orm・emissive)。変えたら変換し直す(cook)。元に戻せない
        std::optional<asset::texture_format::usage> texture_usage( std::string_view source ) const;   // 読めなければ無し
        bool set_texture_usage( std::string_view source, asset::texture_format::usage usage );
        std::optional<std::string> rename( std::string_view source, std::string_view new_name );   // 新しい名前
        std::optional<std::string> move( std::string_view source, std::string_view folder );       // 新しい名前
        bool remove( std::string_view source );
        // まとめて(1 つの操作。元に戻すも 1 回)。途中でできなければ、それまでの分を戻して失敗
        // 動かしたもの(前と後。同じフォルダにあるもの・選んだフォルダの中のもの・行き先とその先祖のフォルダは飛ばす)
        std::optional<std::vector<asset_relocation>> move_many( const std::vector<asset_item>& items, std::string_view folder );
        bool remove_many( const std::vector<asset_item>& items );   // 選んだフォルダの中のものはフォルダごと

        std::optional<std::string> create_folder( std::string_view parent );                          // 作ったフォルダ
        std::optional<std::string> rename_folder( std::string_view folder, std::string_view new_name );   // 新しいフォルダの名前
        bool remove_folder( std::string_view folder );

    private:
        void open_trash( const std::filesystem::path& trash_root );
        bool pinned( std::string_view source ) const;
        bool folder_pinned( std::string_view folder ) const;
        bool release_all( const asset_presence& presence );   // 消すものを開いているタブを閉じる(閉じられないものがあれば false)
        void report( const ne::error& failure ) const;
        void report_moves( const moved_assets& moved ) const;
        std::filesystem::path slot_path( u64 slot ) const;

        // ファイルと一覧を変える(履歴には残さない)
        bool relocate( const asset_relocation& change );
        bool hide( asset_presence& presence );         // 退避する(一覧から外す。戻すときの一覧の項目をコピーする)
        bool show( const asset_presence& presence );   // 退避から戻す(一覧に足す)

        std::optional<asset_focus> apply_change( asset_change& change, bool undo );
        std::optional<asset_focus> apply_changes( std::vector<asset_change>& changes, bool undo );
        bool apply( asset_record& record, bool undo );
        void discard( const asset_record& record );

        asset_catalog& m_catalog;
        const text_catalog& m_texts;
        std::filesystem::path m_source_root;
        asset_workspace* m_workspace;
        std::function<void( const asset_focus& )> m_restored;
        std::function<void( std::string_view )> m_cook;
        std::filesystem::path m_trash;   // この起動の退避のフォルダ
        std::ofstream m_lock;            // m_trash/.lock(開いている間は使っているマーク)
        stylesheet_index m_stylesheets;   // <stylesheet src> を直す .nui を探す
        u64 m_next_slot = 1;
        asset_history m_history;   // 最初に壊れる(捨てるときに上のものを使う)
    };
}
