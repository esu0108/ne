# ne が扱う言語とフォントの表(ここだけに書く)。
#
# - フォント: Noto Sans の系統(google/fonts の OFL)。ne_fetch_catalog_fonts() が取り、ne_deploy_editor() がエディタの隣に、
#   プロジェクトを作るとき(ne/project/project.h)に assets/fonts に置く。
# - 言語: ゲームが対応できる言語と、その字を出すのに要るフォント(Noto Sans はいつも入るので、それで足りる言語は latin)。
# - C++ の表(ne/core/language_catalog.h)は、ne_write_language_catalog() がこの表から生成する。
#
# 言語を足す: 言語の表に 1 行。専用のフォントが要るなら、フォントの表にも 1 行(SHA256 と大きさは取ったファイルのもの)。
# 右から左に書く文字(アラビア文字など)は ne_ui がまだ並べられないので足さない。

set( NE_NOTO_COMMIT "5026800714d07231937d92eb4cceabf06e05d74e" )   # google/fonts
set( NE_NOTO_DIR "${NE_DEPS_DIR}/noto_fonts" )                      # 取ってきたフォントの置き場

# フォント: 名前|見せる名前|google/fonts のフォルダ|元のファイル名|置くファイル名|SHA256|OFL.txt の SHA256|バイト数|先に使う言語(, 区切り。空ならどの言語でも)
# 先頭は Noto Sans(ラテン・ギリシャ・キリル。いつも入れる)。CJK は漢字の字形が地域で違うので言語ごと
set( ne_cjk_license "1c05c68c34f9708415aada51f17e1b0092d2cea709bf4a94cd38114f9e73d7d9" )   # CJK の OFL.txt(どれも同じ)
set( NE_CATALOG_FONTS
    "latin|Noto Sans|notosans|NotoSans%5Bwdth,wght%5D.ttf|NotoSans.ttf|bfb7bb691513f12e734dc346c03a03f784912432d7e3fa8e56efcf906fe86b3d|cee9892f9f0cc8fe882c9e9537ee6a89621d86ee7ceaf70b02e2b2b1c25c061a|2049096|"
    "ja|Noto Sans JP|notosansjp|NotoSansJP%5Bwght%5D.ttf|NotoSansJP.ttf|c2f3b4d463500a2ddcd3849cded1fceeb9fd6d1c32e6cbecd568453ba50fc68f|${ne_cjk_license}|9589900|ja"
    "sc|Noto Sans SC|notosanssc|NotoSansSC%5Bwght%5D.ttf|NotoSansSC.ttf|a3041811a78c361b1de50f953c805e0244951c21c5bd412f7232ef0d899af0da|${ne_cjk_license}|17772300|zh-Hans,zh-CN,zh-SG,zh"
    "tc|Noto Sans TC|notosanstc|NotoSansTC%5Bwght%5D.ttf|NotoSansTC.ttf|864727d210d54f2537bbe23b3a839436c3992af72de9322af5270897246bd44f|${ne_cjk_license}|11941968|zh-Hant,zh-TW,zh-HK,zh-MO"
    "kr|Noto Sans KR|notosanskr|NotoSansKR%5Bwght%5D.ttf|NotoSansKR.ttf|194018e6b2b293a7964f037b25c0249ce1418bc9ab3c971060a03aa57861e252|${ne_cjk_license}|10414588|ko" )

# 言語: タグ(BCP 47)|その言語での名前|英語の名前(探すとき)|フォントの名前
set( NE_CATALOG_LANGUAGES
    "en|English|English|latin"
    "fr|Français|French|latin"
    "de|Deutsch|German|latin"
    "es|Español|Spanish|latin"
    "it|Italiano|Italian|latin"
    "pt|Português|Portuguese|latin"
    "pl|Polski|Polish|latin"
    "ru|Русский|Russian|latin"
    "ja|日本語|Japanese|ja"
    "zh-Hans|简体中文|Chinese (Simplified)|sc"
    "zh-Hant|繁體中文|Chinese (Traditional)|tc"
    "ko|한국어|Korean|kr" )

# ne_fetch_catalog_fonts( <フォントとライセンスのパスを受け取る変数> )
# 表のフォントを全部(合わせて約 50 MB)、ライセンス(<名前>.OFL.txt)と一緒に NE_NOTO_DIR に取る(取ってあれば取らない)
function( ne_fetch_catalog_fonts out_var )
    set( url "https://raw.githubusercontent.com/google/fonts/${NE_NOTO_COMMIT}/ofl" )
    set( files )
    foreach( record IN LISTS NE_CATALOG_FONTS )
        string( REPLACE "|" ";" fields "${record}" )
        list( GET fields 2 folder )
        list( GET fields 3 source )
        list( GET fields 4 file_name )
        list( GET fields 5 hash )
        list( GET fields 6 license_hash )
        string( REGEX REPLACE "\\.ttf$" ".OFL.txt" license_name "${file_name}" )
        ne_fetch_file( "noto/${file_name}" "${url}/${folder}/${source}" "${hash}" "${NE_NOTO_DIR}" "${file_name}" )
        ne_fetch_file( "noto/${license_name}" "${url}/${folder}/OFL.txt" "${license_hash}" "${NE_NOTO_DIR}" "${license_name}" )
        list( APPEND files "${NE_NOTO_DIR}/${file_name}" "${NE_NOTO_DIR}/${license_name}" )
    endforeach()
    set( ${out_var} "${files}" PARENT_SCOPE )
endfunction()

# ne_write_language_catalog( <出力する .inc> )
# 表を C++ にする(engine/src/core/language_catalog.cpp が読む)。中身が同じなら書き換えない(作り直しを起こさない)
function( ne_write_language_catalog output )
    set( fonts_code "" )
    set( tag_arrays "" )
    set( keys )
    set( index 0 )
    foreach( record IN LISTS NE_CATALOG_FONTS )
        string( REPLACE "|" ";" fields "${record}" )
        list( LENGTH fields count )
        list( GET fields 0 key )
        list( GET fields 1 name )
        list( GET fields 4 file_name )
        list( GET fields 7 bytes )
        set( tags "" )
        if( count GREATER 8 )
            list( GET fields 8 tags )
        endif()
        string( REPLACE "," ";" tag_list "${tags}" )
        list( LENGTH tag_list tag_count )
        set( quoted "" )
        foreach( tag IN LISTS tag_list )
            string( APPEND quoted " \"${tag}\"," )
        endforeach()
        string( APPEND tag_arrays "    inline constexpr std::array<std::string_view, ${tag_count}> font_${index}_tags = {${quoted} };\n" )
        string( APPEND fonts_code "        { \"${key}\", \"${name}\", \"${file_name}\", ${bytes}, font_${index}_tags },\n" )
        list( APPEND keys "${key}" )
        math( EXPR index "${index} + 1" )
    endforeach()
    set( languages_code "" )
    foreach( record IN LISTS NE_CATALOG_LANGUAGES )
        string( REPLACE "|" ";" fields "${record}" )
        list( GET fields 0 tag )
        list( GET fields 1 native )
        list( GET fields 2 english )
        list( GET fields 3 font )
        if( NOT font IN_LIST keys )
            message( FATAL_ERROR "[ne] 言語 ${tag} のフォント ${font} が、フォントの表(cmake/ne_languages.cmake)にありません" )
        endif()
        string( APPEND languages_code "        { \"${tag}\", \"${native}\", \"${english}\", \"${font}\" },\n" )
    endforeach()
    set( text "// 生成したファイル(cmake/ne_languages.cmake の ne_write_language_catalog())。手で直さない\n\n" )
    string( APPEND text "${tag_arrays}\n" )
    string( APPEND text "    inline constexpr catalog_font fonts[] = {\n${fonts_code}    };\n\n" )
    string( APPEND text "    inline constexpr catalog_language languages[] = {\n${languages_code}    };\n" )
    file( CONFIGURE OUTPUT "${output}" CONTENT "${text}" )
endfunction()
