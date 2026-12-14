#pragma once

// エディタで開いている対象(editor_document)を持つ(editor_documents が持つ)。
//
// - シーンは attach() でつなぐ(持たない。閉じない)。ほかはアセットの種類ごとに add_kind() した作り方で open() し、真ん中の
//   タブ(ドッキングのパネル doc.<番号>。配置には残さない)に開いて持つ。同じファイルをもう一度開けば、そのタブを選ぶ
//   (ファイルが空のものは種類ごとに 1 つ)
// - 対象はワークスペースに属する(開いた種類の document_placement::workspace。シーンは attach() で渡したもの)。
//   選んでいる対象は今のワークスペースの対象だけ: パネルが新しく見えた対象、またはパネルの中を押した対象(見えるものが無くなれば、
//   見えている最初の対象)。set_workspace() で切り替えると、そのワークスペースで最後に選んだ対象に戻る(無ければ選んでいる対象は無し)。
//   元に戻す・保存・ステータスバーはその対象に。process() はすべての対象を動かす(並べて見えていれば、選んでいなくても触れる)
// - タブの題は対象の title() に、未保存なら前に ●
// - 保存は save()(Ctrl+S・ファイルメニュー・閉じるときの確認)と save_all()(すべて保存)を通す。結果はログと、しばらくステータスバー
//   (status())に出す(対象の save() は書くだけ)
// - タブの × で閉じる: 未保存なら確認する(保存 / 保存しない / キャンセル)。ウィンドウを閉じる: 未保存の対象を順に確認する
//   (request_close() が false なら確認を出している。answer() に押したボタンを渡し、true ならウィンドウを閉じてよい)
// - 対象の問い(editor_document::take_question()): ほかの確認の途中でなければ process() で聞き、answer() のボタンを対象の answered() へ。
//   閉じる確認が始まる・聞いた対象を閉じるときは、問いを cancel のボタンで終える
//
//   documents.attach( scene, "scene" );
//   documents.add_kind( "render_pipeline", []( const document_open& o ) { return make_pipeline_document( o ); } );
//   // 毎フレーム: 外枠の begin_frame() の後
//   documents.process( frame );           // 選ぶ対象・× の確認・すべての対象の中身
//   …ツールが対象を変える…
//   documents.update( dt, interacting );   // すべての対象の文と、元に戻すの記録

#include "ne/core/result.h"
#include "ne/editor/text_catalog.h"
#include "ne/ui/dock.h"

#include "confirm_dialog.h"
#include "editor_document.h"
#include "editor_frame.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ne::editor
{
    // save_all() の結果
    struct save_all_result
    {
        u32 saved = 0;
        u32 not_saved = 0;   // 未保存のまま残ったもの(保存できない状態・書けなかった)
    };

    // 開くときに作り方へ渡すもの
    struct document_open
    {
        std::filesystem::path file;
        std::string panel;          // 対象のタブ(panels() で返す)
        const document_host& host;  // view はそのタブの中身
    };

    using document_factory = std::function<result<std::unique_ptr<editor_document>>( const document_open& )>;

    // 開いたタブを置く所: 同じ種類のタブが見えていればその隣(タブとして)。無ければ neighbor のパネルの side に share の割合で
    // (neighbor が出ていなければ、選んでいる対象の隣)
    // 開く所: 同じ並び(group。空なら同じ種類)の見えているタブがあればその隣(同じタブの並び)、無ければ neighbor の side
    // (neighbor が出ていなければ選んでいる対象の隣)
    struct document_placement
    {
        std::string group;   // 同じ名前の種類どうしを同じタブの並びに置く(.nui と .nss は "ui")
        std::string neighbor;
        ui::dock_side side = ui::dock_side::center;
        float share = 0.5f;
        std::string workspace;   // 開くワークスペース(空なら今のワークスペース。editor_app が切り替えてから開く)
    };

    // 開くファイル → タブの対象のファイル(1 つのタブで幾つものファイルを持つ種類。ローカライズは .ntxt → strings のフォルダ)
    using document_file_of = std::function<std::filesystem::path( const std::filesystem::path& )>;

    struct document_manager_desc
    {
        ui::dock_space& dock;
        ui::document& doc;
        ui::interaction& input;
        ui::ui_root& root;
        const text_catalog& texts;
        confirm_dialog& dialog;
        ui::clipboard* clipboard = nullptr;
        std::string home_panel; // 開いたタブを並べる所(選んでいる対象のパネルが見えていないとき。シーンのパネル)
        std::string workspace;   // 初めのワークスペース
    };

    class document_manager final : non_copyable
    {
    public:
        static constexpr std::string_view panel_prefix = "doc.";

        explicit document_manager( document_manager_desc desc );
        ~document_manager();
        document_manager( document_manager&& ) = delete;
        document_manager& operator=( document_manager&& ) = delete;

        // 対象が中身を作るときに使う(シーンのタブ。view は無し)
        document_host host() const;

        void attach( editor_document& document, std::string_view workspace_name = {} );   // 最初につないだものが初めの選んでいる対象
        void add_kind( std::string_view asset_type, document_factory factory, document_placement placement = {}, document_file_of file_of = {} );
        bool can_open( std::string_view asset_type ) const;
        std::string_view workspace_of( std::string_view asset_type ) const noexcept;   // document_placement::workspace(無ければ空)
        // ワークスペースを切り替える(そこで最後に選んだ対象を選ぶ。無ければ選んでいる対象は無し)。ドッキングの配置を替えた後、開く前に呼ぶ
        void set_workspace( std::string_view workspace_name );
        std::string_view workspace() const noexcept { return m_workspace; }
        bool has_open( std::string_view asset_type ) const;   // その種類のタブを開いている
        // 開いて選ぶ(開いていればそのタブを選ぶ)。種類が無い・開けなければエラー(ログにも出す)。
        // 開いた・選んだ対象に reveal( file, anchor ) を呼ぶ
        result<editor_document*> open( std::string_view asset_type, const std::filesystem::path& file, std::string_view anchor = {} );
        editor_document* find( const std::filesystem::path& file ) noexcept;

        // 選んでいる対象(今のワークスペースに無ければ nullptr)
        editor_document* active() noexcept { return m_active ? m_entries[ *m_active ].document : nullptr; }
        const editor_document* active() const noexcept { return m_active ? m_entries[ *m_active ].document : nullptr; }
        bool is_active( const editor_document& document ) const noexcept { return active() == &document; }
        // 選んでいる対象の元に戻す(無ければ何もできない履歴)
        edit_history& history() noexcept { return active() != nullptr ? active()->history() : m_no_history; }
        std::size_t size() const noexcept { return m_entries.size(); }
        bool any_modified() const;
        bool modified_in( std::string_view workspace_name ) const;   // そのワークスペースに未保存の対象がある
        bool typing() const;   // どれかの対象が入力フィールドに打っている

        // 対象を保存する。結果はログとステータスバーに出す(失敗はエラーでも返す)
        result<void> save( editor_document& document );
        // 未保存の対象をすべて保存する(保存できない状態のものは飛ばす)。件数をステータスバーに出す
        save_all_result save_all();
        bool can_save_all() const;   // 未保存で、保存できる対象がある
        // ステータスバー: 保存の結果をしばらく、それ以外は選んでいる対象の status()
        std::string status() const;

        void process( const editor_frame& frame );
        // process() で対象が求めた「別の対象を開いて」(editor_document::take_link())。呼ぶ側がワークスペースを選んで open() する
        std::vector<document_link> take_links() { return std::exchange( m_links, {} ); }
        void update( float delta_time, bool interacting );

        // 閉じる(ウィンドウ)。true なら閉じてよい
        bool request_close();
        // 確認の答え(confirm_dialog::chosen())。true ならウィンドウを閉じてよい(閉じる要求をもう一度出す)。対象の問いなら対象へ渡す
        bool answer( u32 button );
        bool questioning() const noexcept { return m_questioner != nullptr; }   // 対象の問いを聞いている
        bool asking() const noexcept { return m_closing != closing::none; }
        // タブを閉じる(未保存なら確認する。シーンは閉じない)
        void close( editor_document& document );
        // 元ファイルが動いた(アセットのパネル): すべての対象に references_moved() と、自分のファイルが動いた対象に file_moved()
        void files_moved( const std::filesystem::path& source_root, const asset_moves& moves );
        // エディタがアセットを変換し終えた: すべての対象に assets_cooked()
        void assets_cooked( std::span<const asset::asset_entry> cooked );
        // 変換できなかった: すべての対象に assets_cook_failed()
        void assets_cook_failed( std::span<const cook_failure> failed );
        // すべての対象に submit_views()(タブが見えているか添えて)
        void submit_views( app::frame_context& frame );
        // 確認せずにタブを閉じる(未保存の変更は捨てる。アセットのパネルで元ファイルを削除するとき)。シーン・閉じる確認の途中のものは閉じず false
        bool discard( editor_document& document );

    private:
        struct entry
        {
            editor_document* document = nullptr;
            std::unique_ptr<editor_document> owned;   // 開いたもの(シーンは無し)
            std::string asset_type;
            bool visible = false;                     // 前のフレームにどれかのパネルが見えていた
            std::string shown_title;                  // タブに出している題
            std::string workspace;                    // 属するワークスペース
            u64 chosen = 0;                           // 最後に選んだ順(0 は選んだことが無い)
        };

        struct kind
        {
            std::string asset_type;
            document_factory open;
            document_placement placement;
            document_file_of file_of;
        };

        enum class closing : u8
        {
            none,
            tab,
            window,
        };

        std::size_t index_of( const editor_document& document ) const noexcept;
        void activate( std::optional<std::size_t> index );   // 無しなら選んでいる対象を無しに
        bool in_workspace( const entry& e ) const;
        std::optional<std::size_t> last_chosen() const;   // 今のワークスペースで最後に選んだ対象
        void choose_active( const editor_frame& frame );
        void refresh_titles();
        void handle_close_requests();
        void ask_next();
        void ask_question();       // 対象の問いがあれば聞く
        void cancel_question();    // 聞いている問いを cancel のボタンで終える
        result<void> write( editor_document& document );   // 保存してログに出す
        void show_message( std::string message );
        void remove( std::size_t index );
        std::string panel_beside() const;

        ui::dock_space& m_dock;
        ui::document& m_doc;
        ui::interaction& m_input;
        ui::ui_root& m_root;
        const text_catalog& m_texts;
        confirm_dialog& m_dialog;
        ui::clipboard* m_clipboard;
        std::string m_home_panel;
        std::vector<kind> m_kinds;
        std::vector<entry> m_entries;
        std::string m_message;          // 保存の結果(m_message_time の間ステータスバーに出す)
        float m_message_time = 0.0f;
        std::optional<std::size_t> m_active;   // 選んでいる対象の番号(無ければ空)
        std::string m_workspace;         // 今のワークスペース
        u64 m_chosen = 0;                // 選んだ回数(entry::chosen)
        empty_history m_no_history;
        u32 m_next_panel = 1;
        closing m_closing = closing::none;
        std::vector<document_link> m_links;
        std::vector<editor_document*> m_queue;   // 確認する対象(先頭を聞いている)
        editor_document* m_questioner = nullptr; // 問いを聞いている対象
        u32 m_question_cancel = 0;
        bool m_allowed = false;                  // ウィンドウを閉じてよい(次の要求は通る)
    };
}
