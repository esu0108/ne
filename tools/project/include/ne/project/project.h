#pragma once

// ne のゲームのプロジェクト(ランチャーが使う。テストは画面なしで確認する)。
//
// - create(): フォルダに雛形(tools/project/templates/game。CMakeLists.txt が FetchContent で ne を入れる)を書き出す。
//   書き出したファイルはプロジェクトの物(自由に直してよい)。置き換えるのは {{name}}・{{engine}}・{{engine_version}}・
//   {{languages}}(ja, en)・{{language_strings}}("ja", "en")・{{modules}}(physics, nav)と、選んだ追加モジュールの行
//   ({{module_includes}}・{{module_list}}・{{module_libraries}}。下の module_options())と {{guid:<キー>}}(プロジェクトごとに新しい GUID。同じキーは
//   どのファイルでも同じ値: 雛形の .nmeta と、それを指すシーンのファイルを合わせる)と、雛形の言葉 {{text:<キー>}}(シーンのエンティティの名前など。
//   create() に渡した messages の言語。同じキーはどのファイルでも同じ値なので、ゲームのコードもシーンと同じ名前で探せる)だけ。
// - open(): プロジェクトのフォルダ(project.nproj を持つ)を読む。
// - default_engine() など: この ne_project をビルドした ne の値。
// ビルドと起動は ne/project/build.h、最近のプロジェクトは ne/project/recent.h、アイコンは ne/project/icon.h。
// 人に見せる文(エラーとビルドの状態の行)の言語は、関数に渡す messages で選ぶ(ne/project/messages.h。エントリポイントの create()・open()・build()・
// background_build・open_in_ide() は必ず渡す。ほかの関数(normalize_modules() など)は省略でき、省略すると英語)。

#include "ne/core/result.h"
#include "ne/project/messages.h"

#include <filesystem>
#include <functional>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace ne::project
{
    // ne の入れ方: 公開した ne(Git の URL とバージョンのタグ)か、手元の ne のフォルダ
    struct engine_git
    {
        std::string repository;
        std::string tag;
    };
    struct engine_folder
    {
        std::filesystem::path folder;
    };
    using engine_source = std::variant<engine_git, engine_folder>;

    struct project_desc
    {
        std::string name;   // CMake のターゲットと実行ファイルの名前(valid_name())
        engine_source engine;
        // ゲームが対応する言語(ne/core/language_catalog.h の表のタグ。1 つ以上)。assets/fonts には、その字を出すのに要るフォント
        // (Noto Sans と、要る CJK のフォント)を入れ、project.nproj に残す
        std::vector<std::string> languages = { "en" };
        // 追加モジュール(module_options() の id)。雛形のコードがモジュールを足し、CMake がそのライブラリをリンクする
        std::vector<std::string> modules;
        // ゲームのアイコンにする画像(ne/project/icon.h が読めるもの)。空なら ne の既定のアイコン。icon/app.ico にして置く
        std::filesystem::path icon;
    };

    // 選べる追加モジュール(並びは表の順。雛形にもこの順で入る)
    struct module_option
    {
        std::string_view id;         // "physics" など(project.nproj に残す)
        std::string_view header;     // 雛形の game.cpp が読むヘッダー
        std::string_view type;       // runtime_desc::modules に足すもの(ne::app::physics_module)
        std::string_view library;    // ゲームがリンクする CMake のターゲット(そのヘッダーを使うため)
        std::string_view comment;    // 雛形の行に付ける説明
        std::string_view requires_module;   // 一緒に要るモジュールの id(無ければ空)
    };
    std::span<const module_option> module_options() noexcept;
    const module_option* find_module_option( std::string_view id ) noexcept;

    // 表の順に並べ、同じものは 1 つにし、一緒に要るものを足す。知らない id はエラー(空はよい)
    result<std::vector<std::string>> normalize_modules( std::span<const std::string> modules, const messages& texts = {} );

    // プロジェクトの名前として使える(英字で始まり、英数字・_・- だけ)
    bool valid_name( std::string_view name ) noexcept;

    // 言語を確認、表の綴りにする("zh-hans" → "zh-Hans"。同じものは 1 つに)。空か、知らない言語があればエラー
    result<std::vector<std::string>> normalize_languages( std::span<const std::string> languages, const messages& texts = {} );

    // 雛形を書き出し、fonts(フォントのファイルのあるフォルダ)から assets/fonts へ、desc.languages に要るフォントをコピーし、
    // アイコン(desc.icon)を icon/app.ico に書く。フォルダは無いか空であること(あれば作る)。空でないか、言語が正しくないか、
    // フォントが足りないか、アイコンの画像が読めなければ失敗して何も書かない
    result<void> create( const std::filesystem::path& folder, const project_desc& desc, std::string_view engine_version,
                         const std::filesystem::path& fonts, const messages& texts );

    // 雛形のファイル(exe に埋め込んである。path は雛形のフォルダからの相対パス)
    struct template_file
    {
        std::string_view path;
        std::string_view data;
    };
    std::span<const template_file> templates() noexcept;

    // 雛形の {{guid:<キー>}} の値。1 つのプロジェクトを作る間、同じキーには同じ GUID(初めてのキーなら作る)
    class template_guids
    {
    public:
        std::string_view get( std::string_view key );

    private:
        std::map<std::string, std::string, std::less<>> m_values;
    };

    // {{name}} などを置き換える(知らない {{…}} はそのまま)。雛形の言葉 {{text:<キー>}} は texts の言語にする
    std::string render_template( std::string_view text, const project_desc& desc, std::string_view engine_version, template_guids& guids,
                                 const messages& texts );

    struct project_info
    {
        std::filesystem::path folder;
        std::string name;
        std::string engine_version;   // 作ったときの ne のバージョン
        std::vector<std::string> languages;   // ゲームが対応する言語(作ったときに選んだもの)
        std::vector<std::string> modules;     // 追加モジュール(作ったときに選んだもの。無ければ空)
        std::filesystem::path icon;           // icon/app.ico(無ければ空。アイコンを持つ前に作ったプロジェクト)
    };
    inline constexpr std::string_view project_file_name = "project.nproj";

    result<project_info> open( const std::filesystem::path& folder, const messages& texts );

    // この ne_project をビルドした ne(CMake が決めた値。installation.cpp)
    engine_source default_engine();          // NE_PROJECT_GIT_REPOSITORY があればその URL とバージョンのタグ、無ければ ne のフォルダ
    std::string_view engine_version() noexcept;
}
