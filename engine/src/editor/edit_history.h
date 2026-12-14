#pragma once

// 元に戻す・やり直すの共通の形(エディタで開いている対象ごとに 1 つ。editor_document::history())。
//
// - update( interacting ): 毎フレーム、ツールが対象を変えた後に。interacting(ボタンを押している・入力フィールドを使っている)の間の変化は
//   まとめ、終わったら 1 つの操作にする。commit() は待っている変化を今すぐ操作にする(元に戻す・保存の前)
// - undo_name() / redo_name(): 次に戻す・やり直す操作の名前(編集メニューに出す。無ければ空)
//
// snapshot_history: 対象の状態を文字列にコピーして前と後を残す形(パイプラインの定義・UI のファイルのように小さいもの)。
//
//   snapshot_history history( [ & ] { return desc.to_text(); }, [ & ]( std::string_view text ) { desc = parse( text ); } );
//   history.reset();                          // 開いた・読み直した状態から記録する
//   desc.entries.push_back( … );
//   history.changed( "機能を足す" );          // 変えたら知らせる(知らせたフレームだけコピーする。名前は最初のもの)
//   history.update( dragging );               // まとめ終わったら、前と違えば 1 つの操作に
//   history.mark_saved(); history.modified(); // 保存した位置と比べる(戻す・やり直すで保存した状態に戻れば false)
//
// - 戻す・やり直すは restore() で状態を書き戻す(その間の changed() は記録しない)。新しい操作を残すと、やり直しの履歴は捨てる。
//   limit を超えた古い操作は捨てる(保存した位置が捨てた所なら、どこに戻っても modified())

#include "ne/core/types.h"

#include <cstddef>
#include <deque>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ne::editor
{
    // 幾つもの文字を snapshot_history の 1 つの状態にまとめる・分ける(区切りは \x1e。部分は区切りを含まないこと)
    inline constexpr char state_separator = '\x1e';
    std::string join_states( std::span<const std::string_view> parts );
    std::vector<std::string_view> split_states( std::string_view state );   // 区切りが無ければ 1 つ

    class edit_history
    {
    public:
        virtual ~edit_history() = default;

        virtual void update( bool interacting ) = 0;
        virtual void commit() = 0;
        virtual bool can_undo() const = 0;
        virtual bool can_redo() const = 0;
        virtual std::string undo_name() const = 0;
        virtual std::string redo_name() const = 0;
        virtual void undo() = 0;
        virtual void redo() = 0;
    };

    // 何もできない履歴(元に戻す対象が無いとき)
    class empty_history final : public edit_history
    {
    public:
        void update( bool ) override {}
        void commit() override {}
        bool can_undo() const override { return false; }
        bool can_redo() const override { return false; }
        std::string undo_name() const override { return {}; }
        std::string redo_name() const override { return {}; }
        void undo() override {}
        void redo() override {}
    };

    class snapshot_history final : public edit_history
    {
    public:
        static constexpr std::size_t default_limit = 100;
        using capture_function = std::function<std::string()>;
        using restore_function = std::function<void( std::string_view )>;

        snapshot_history( capture_function capture, restore_function restore, std::size_t limit = default_limit );

        void reset();   // 今の状態を前の状態(保存した状態)にし、履歴を捨てる
        // 履歴の中の状態をすべて fix で直す(ファイルが動いて、中身が指す名前を書き換えたとき。戻すと古い名前に戻らないように)
        void rewrite_states( const std::function<std::string( std::string_view )>& fix );
        void changed( std::string_view name );
        void mark_saved() noexcept { m_saved = m_position; }
        bool modified() const noexcept { return m_pending || m_saved != m_position; }

        void update( bool interacting ) override;
        void commit() override;
        bool can_undo() const override { return m_position > 0; }
        bool can_redo() const override { return m_position < m_operations.size(); }
        std::string undo_name() const override { return can_undo() ? m_operations[ m_position - 1 ].name : std::string(); }
        std::string redo_name() const override { return can_redo() ? m_operations[ m_position ].name : std::string(); }
        void undo() override;
        void redo() override;

        std::size_t size() const noexcept { return m_operations.size(); }
        const std::string& state() const noexcept { return m_state; }   // 前の状態(最後に操作にしたか戻した状態)

    private:
        struct operation
        {
            std::string name;
            std::string before;
            std::string after;
        };

        void apply( const std::string& text );

        capture_function m_capture;
        restore_function m_restore;
        std::size_t m_limit;
        std::string m_state;
        std::deque<operation> m_operations;
        std::size_t m_position = 0;
        std::optional<std::size_t> m_saved = 0;   // 保存した状態の位置(捨てたら無し)
        bool m_pending = false;
        std::string m_pending_name;
        bool m_restoring = false;
    };
}
