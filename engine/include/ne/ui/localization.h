#pragma once

// UI の文字の翻訳: .nui に "@キー" と書いた文字の要素とツールチップ(tooltip 属性)を、表(text_lookup)の今の言語の文字にする。
//
//   ui::string_table strings;   // または editor::text_catalog(ツールのテキスト)
//   ui::document_localizer localizer( doc, strings );
//   localizer.apply( instance.root() );   // 作った要素のうち "@" で始まる文字とツールチップを覚えて訳す
//   localizer.refresh();                  // 毎フレーム: 表の version() が変わったら書き直す
//
// - "@@" で始まる文字は、先頭の "@" を 1 つ外してそのまま出す("@" そのものを出す)
// - 表に無いキーは書いたまま("@キー")出し、missing() で分かる(エディタがマークを付ける)
// - 訳はスタイルの無い文字として入れる(リッチテキスト <rich> の中の一部は訳さない)

#include "ne/core/types.h"
#include "ne/ui/document.h"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ne::ui
{
    // キーから今の言語の文字を引く表
    class text_lookup
    {
    public:
        virtual ~text_lookup() = default;
        virtual std::optional<std::string_view> find( std::string_view key ) const = 0;   // キーの文を引く(無ければ無し)
        virtual u64 version() const noexcept = 0;   // 言語や中身が変わるたびに増える番号
    };

    // 文字の要素の文字が訳すもの("@キー"。空白・改行を含まず、"@@" で始まらない)ならキー。エディタがプロジェクトのキーを集めるときも
    std::optional<std::string_view> localized_key( std::string_view text ) noexcept;
    // 書いた文字("@キー"・"@@…"・ふつうの文字)を、見せる文字にする(表に無いキーは書いたまま)
    std::string localized_text( const text_lookup& texts, std::string_view written );

    class document_localizer final : non_copyable
    {
    public:
        document_localizer( document& doc, const text_lookup& texts ) : m_doc( doc ), m_texts( texts ) {}

        // root と子孫の文字の要素とツールチップのうち、"@" で始まるもの(.nui に書いたまま)を覚え、訳す。消えた要素は忘れる
        void apply( node root );
        // 表が変わっていれば(text_lookup::version())、覚えた要素を書き直す。毎フレーム呼んでよい
        void refresh();
        void clear() noexcept { m_entries.clear(); }

        std::size_t size() const noexcept { return m_entries.size(); }
        // 表に無いキー(要素とキー。apply() / refresh() の時点)
        std::vector<std::pair<node, std::string>> missing() const;
        std::optional<std::string_view> key_of( node n ) const noexcept;   // 覚えた文字の要素のキー(無ければ無し。ツールチップのキーは含まない)

    private:
        // 要素のうち訳す所
        enum class part : u8
        {
            text,
            tooltip,
        };
        struct entry
        {
            node target;
            part where = part::text;
            std::string key;
            bool found = false;
        };
        void collect( node n );
        void collect( node n, part where );
        const std::string& written( node n, part where ) const noexcept;
        void replace( node n, part where, std::string_view text );
        const entry* find( node n, part where ) const noexcept;
        void write( entry& e );

        document& m_doc;
        const text_lookup& m_texts;
        std::vector<entry> m_entries;
        u64 m_version = 0;
    };
}
