#pragma once

// テキストのファイルを 1 つ開くタブの共通(nss・ninput・ランタイム設定・マテリアルの対象が派生する)。
// 文字と保存した文字、元に戻す(文字をコピーする snapshot_history)、読み込み・保存・外での変更を持つ。
//
// - 派生は中身を作り終えたらコンストラクターの終わりで open() を呼ぶ(読んで、元に戻すを始める)
// - 文字が替わったら(読んだ・元に戻した・set_text()・change())text_changed() を呼ぶ。派生は text() を読み直して中身を作り直す。
//   派生が中身を直してから文字にしたときは replace_text()(text_changed() は呼ばない)
// - 読めない: read_failed( 理由 )。空の文字で開くなら clear_text() して true を返す(既定は文字をそのままにして false)
// - 保存: 書いて置き換え、after_save() を呼び、変換を頼む(コンストラクターの saved があれば)
// - 外で書き換えた: update() が 0.5 秒ごとに見て、直していなければ読み直す(元に戻すの履歴は捨てる)。
//   update() を上書きした派生は text_file_document::update() を呼ぶ

#include "edit_history.h"
#include "editor_document.h"
#include "watched_file.h"

#include <filesystem>
#include <string>
#include <string_view>

namespace ne::editor
{
    class text_file_document : public file_document
    {
    public:
        std::string title() const override;   // ファイルの名前
        bool modified() const override { return m_text != m_saved; }
        bool can_save() const override { return modified(); }
        result<void> save() override;
        bool can_revert() const override { return true; }
        void revert() override;   // ファイルから読み直す
        edit_history& history() override { return m_history; }
        void update( float delta_time ) override;
        void file_moved( const std::filesystem::path& to ) override;

        const std::string& text() const noexcept { return m_text; }

    protected:
        text_file_document( std::filesystem::path path, cook_request saved = {} );

        void open();
        void set_text( std::string next );                             // 替える(元に戻すには積まない)
        void change( std::string next, std::string_view undo_name );   // 替えて、元に戻すに積む
        void replace_text( std::string next, std::string_view undo_name );
        void clear_text();                                             // 空の文字で開く(read_failed() から)
        const std::string& saved_text() const noexcept { return m_saved; }   // ファイルの文字(最後に読んだか書いた)
        bool on_disk() const noexcept { return m_on_disk; }                // 最後に読めたか、書けた

        virtual void text_changed() = 0;
        virtual bool read_failed( std::string_view reason )
        {
            (void)reason;
            return false;
        }
        virtual void after_save() {}

    private:
        bool load();   // 文字を替えたら true

        std::string m_text;
        std::string m_saved;
        bool m_on_disk = false;
        watched_file m_watch;
        poll_timer m_poll;
        cook_request m_cook;
        snapshot_history m_history;
    };
}
