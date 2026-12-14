#pragma once

// フォントの系統(family)と言語。UI の文字の要素が、どのフォントを使うかを決める。
//
//   ui::font_library fonts;
//   fonts.add( "body", noto_jp, { "ja" } );                             // 言語を付けると、その言語のときに先に使う
//   fonts.add( "body", noto_sc, { "zh-Hans", "zh-CN", "zh-SG", "zh" } );
//   fonts.add( "body", noto );                                          // 言語を付けないもの(どの言語でも)
//   fonts.add( "title", my_title_font );                                // 自分で選んだフォントの系統
//   fonts.set_language( "ja-JP" );                                      // 変えると、使っている UI が文字を並べ直す
//   doc.set_fonts( fonts );   // document / immediate / ui_root / title_bar。fonts はそれより長く生かす
//
// - 系統の並び(先頭から字を探す。text_system::layout() のフォールバック): 今の言語に合うフォント(詳しいタグで合うものから。
//   ne/core/language.h の language_fallbacks())→ 言語を付けないフォント → 残りのフォント。同じ組の中は足した順。
//   漢字は同じ文字でも言語で字形が違う(日本語と中国語など)ので、言語のフォントを先に置いて選び分ける。
//   既定の系統でない系統は、その後に既定の系統のフォントを続ける(題字のフォントに無い字は本文のフォントで出す)
// - 文字の要素は text_content::family(スタイルシートの font-family、リッチテキストの <font=…>、immediate の push_font())で
//   系統を選ぶ。空か、知らない系統なら既定の系統(最初に足した系統)
// - 要素ごとの言語(document::set_language()、.nui の lang 属性。HTML の lang と同じ)があれば、今の言語の代わりにその言語で
//   並べる(fonts( family, language ))。言語の名前を並べる所(「简体中文」「한국어」)を、それぞれの言語の字形で出すため
// - フォントは足した側が持つ(font_library より長く生かす)。ゲームスレッドで使う

#include "ne/core/types.h"

#include <initializer_list>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ne::ui
{
    class font;

    class font_library final : non_copyable
    {
    public:
        font_library() = default;

        // family の最後に font を足す。languages(BCP 47)を付けると、その言語のときに言語を付けないものより先に使う
        void add( std::string_view family, const font& f, std::initializer_list<std::string_view> languages = {} );
        void add( std::string_view family, const font& f, std::span<const std::string_view> languages );

        // other の系統・フォント・言語をコピーして足す(other のフォントは other に足した側が持つ)。clear() で空にする
        void add_from( const font_library& other );
        void clear();

        // 今の言語(BCP 47)。変えると系統の並びを作り直し、version() が増える
        void set_language( std::string_view tag );
        const std::string& language() const noexcept { return m_language; }

        // family の並び。空か、知らない系統なら既定の系統(最初に足した系統。何も無ければ空)
        std::span<const font* const> fonts( std::string_view family = {} ) const noexcept;
        // language(BCP 47)を今の言語とみなした並び(空なら fonts( family ) と同じ)。言語ごとに覚えておく(add() で作り直す)
        std::span<const font* const> fonts( std::string_view family, std::string_view tag ) const;
        bool contains( std::string_view family ) const noexcept;
        const std::string& default_family() const noexcept;

        // 並びが変わるたびに増える(add()・set_language())。使う側はこれで並べ直しを知る
        u64 version() const noexcept { return m_version; }

    private:
        struct font_entry
        {
            const font* face = nullptr;
            std::vector<std::string> languages;   // 小文字、区切りは -
        };
        struct language_order
        {
            std::string language;               // 渡された綴りのまま
            std::vector<const font*> ordered;
        };
        struct family_fonts
        {
            std::string name;
            std::vector<font_entry> entries;          // 足した順
            std::vector<const font*> ordered;    // 今の言語での並び
            mutable std::vector<language_order> by_language;   // fonts( family, language ) の並び(言語ごと)
        };

        family_fonts& find_or_add( std::string_view name );
        const family_fonts* find( std::string_view name ) const noexcept;
        const family_fonts* find_or_default( std::string_view name ) const noexcept;
        void order( family_fonts& f ) const;
        std::vector<const font*> with_fallback( const family_fonts& f, std::span<const std::string> tags ) const;
        static std::vector<const font*> ordered_fonts( std::span<const font_entry> entries, std::span<const std::string> tags );

        std::vector<family_fonts> m_families;   // 足した順(先頭が既定)
        std::string m_language;
        std::vector<std::string> m_language_tags;   // language_fallbacks( m_language )
        u64 m_version = 1;
    };
}
