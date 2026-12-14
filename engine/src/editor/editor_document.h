#pragma once

// エディタで開いている 1 つの対象(シーン・パイプラインの定義・UI のファイル …)の共通の形。document_manager が持ち、真ん中の
// タブで選んでいるものを「選んでいる対象」にする(元に戻す・保存・ステータスバーはその対象に)。中身はそれぞれのタブの中に作る
// (シーンだけはヒエラルキーとインスペクタのパネルも持つ)。
//
// - panels(): 対象のタブ(ドッキングのパネルの名前)。シーンは scene と game、開いた対象は doc.<番号>(document_manager が作る)
// - title(): タブの題(未保存の ● は document_manager が付ける)。file_name(): 保存の確認に出す名前
// - modified(): 保存していない変更がある(毎フレーム見るので軽く。最後に比べた結果でよい)。check_modified() は待たずに比べる
//   (閉じる前)。save() は保存先に書く(失敗はエラー)。結果のログとステータスバーは document_manager::save() が出す
// - process(): 毎フレームすべて(中身の操作。並べて見えていれば、選んでいなくても触れる)。update() も毎フレームすべて
// - set_active(): 選んでいる対象になった / でなくなった
// - history(): 元に戻す・やり直す。document_manager は選んでいるかに関わらず、毎フレームすべての対象の update() を呼ぶ
// - アセットのパネルで元ファイルの名前を変えた・動かした(document_manager::files_moved()): まず references_moved()(中身が動いたものを
//   指していれば直す。file() はまだ前の名前)、自分のファイルが動いていれば file_moved( 新しいパス )。未保存の変更は残す。
//   can_move_file() が false の対象を開いている間は、パネルはそのファイルを動かさない
// - 別の対象を開く(take_link()): 対象が返したものを document_manager が毎フレーム集め(take_links())、editor_app がそのワークス
//   ペースに切り替えて open() する。open() は開いた・選んだ対象の reveal( 求めたファイル, anchor ) を呼ぶ(1 つのタブで幾つもの
//   ファイルを持つ対象が、その所を見せる)
// - 確認する(take_question()): 対象が返したものを document_manager が確認のダイアログで聞き(ほかの確認の途中でなければ)、
//   押したボタンを answered() で返す。ウィンドウ・タブを閉じる確認が始まったら、聞いている問いは cancel のボタンで終わる


#include "ne/asset/asset_database.h"
#include "ne/core/result.h"
#include "ne/core/types.h"
#include "ne/editor/text_catalog.h"
#include "ne/ui/document.h"
#include "ne/ui/interaction.h"
#include "ne/ui/ui_root.h"

#include "asset_path.h"
#include "confirm_dialog.h"
#include "cook_failure.h"
#include "edit_history.h"
#include "editor_frame.h"
#include "profile_source.h"

#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace ne::app
{
    struct frame_context;
}

namespace ne::ui
{
    class clipboard;
}

namespace ne::editor
{
    // 開いてほしい対象(editor_document::take_link())
    struct document_link
    {
        std::string asset_type;
        std::filesystem::path file;
        std::string anchor;   // 見せる所(種類ごとの意味。ローカライズはキー)
    };

    class editor_document : non_copyable
    {
    public:
        virtual ~editor_document() = default;

        virtual std::span<const std::string> panels() const noexcept = 0;
        virtual std::string title() const = 0;
        virtual std::string file_name() const = 0;
        virtual const std::filesystem::path& file() const noexcept = 0;

        virtual bool modified() const = 0;
        virtual void check_modified() {}
        virtual bool can_save() const = 0;
        virtual result<void> save() = 0;
        virtual bool can_revert() const = 0;
        virtual void revert() = 0;
        virtual std::string status() const { return {}; }   // ステータスバー(選んでいるとき)

        virtual edit_history& history() = 0;
        virtual void set_active( bool active ) { (void)active; }
        virtual profile_source* profile() noexcept { return nullptr; }   // GPU プロファイラに出すもの(レンダーパイプライン)
        virtual void update( float delta_time ) { (void)delta_time; }   // 毎フレーム(選んでいなくても。文の時間など)
        virtual void process( const editor_frame& frame ) = 0;
        virtual bool typing() const { return false; }        // 入力フィールドに打っている(3D の画面・ゲームにキーを渡さない)
        virtual bool interacting() const { return false; }   // 元に戻すで 1 つにまとめる操作の途中
        virtual bool can_move_file() const { return false; }
        virtual void file_moved( const std::filesystem::path& to ) { (void)to; }
        virtual void references_moved( const std::filesystem::path& source_root, const asset_moves& moves )
        {
            (void)source_root;
            (void)moves;
        }
        // エディタがアセットを変換し終えた(document_manager::assets_cooked())。変換済みのファイルから読んだものを覚えていれば捨てる
        virtual void assets_cooked( std::span<const asset::asset_entry> cooked ) { (void)cooked; }
        // エディタが元ファイルを変換できなかった(document_manager::assets_cook_failed())
        virtual void assets_cook_failed( std::span<const cook_failure> failed ) { (void)failed; }
        virtual std::optional<document_link> take_link() { return std::nullopt; }
        virtual std::optional<dialog_desc> take_question() { return std::nullopt; }
        virtual void answered( u32 button ) { (void)button; }   // take_question() のボタンの番号
        virtual void reveal( const std::filesystem::path& file_path, std::string_view anchor )
        {
            (void)file_path;
            (void)anchor;
        }
        // テクスチャに描くビューを足す(document_manager::submit_views()。毎フレーム、ほかのビューの後)。visible はタブが見えている
        virtual void submit_views( app::frame_context& frame, bool visible )
        {
            (void)frame;
            (void)visible;
        }
    };

    // 保存した元ファイルの変換を頼む(エディタが変換し直す)。頼めたら true(変換し終えたら assets_cooked()、できなければ assets_cook_failed())
    using cook_request = std::function<bool( const std::filesystem::path& )>;

    // 元ファイルを 1 つ持つ対象(シーン以外)の共通: file() と、動いたファイルに付いていく(パスを替えるだけ。更新の時刻は変わらない)
    class file_document : public editor_document
    {
    public:
        const std::filesystem::path& file() const noexcept final { return m_file; }
        bool can_move_file() const override { return true; }
        void file_moved( const std::filesystem::path& to ) override { m_file = to; }

    protected:
        explicit file_document( std::filesystem::path file_path ) : m_file( std::move( file_path ) ) {}

    private:
        std::filesystem::path m_file;
    };

    // 対象が作るときに受け取るもの(document_manager の作り方・シーンのタブ)
    struct document_host
    {
        ui::document& doc;
        ui::interaction& input;
        ui::ui_root& root;
        const text_catalog& texts;
        ui::clipboard* clipboard = nullptr;
        ui::node view;         // 対象のタブの中身(シーンは無し: シーンとゲームのパネル)
    };
}
