# project — プロジェクトとビルド(ne_project)

ゲームのプロジェクトの作成・ビルド・起動。ランチャー(`ne_launcher`)が使う。ライブラリは `ne_project`。

- `project.h`: 雛形(`tools/project/templates/game/`)から新しいプロジェクトを作り、プロジェクトのフォルダを調べる。
- `build.h`: CMake で構成・ビルドし、ゲームかエディタを起動する(Windows だけ)。
- `ide.h`: プロジェクトのフォルダを IDE で開く(Windows だけ)。
- `icon.h`: ゲームのアイコン(`icon/app.ico`)を作り、実行ファイルに埋め込む。
- `recent.h`: 最近開いたプロジェクトの一覧。

## ヘッダー

- [`ne/project/build.h`](#ne-project-build-h) — プロジェクトのビルドと起動
- [`ne/project/icon.h`](#ne-project-icon-h) — ゲームのアイコン(.ico)
- [`ne/project/ide.h`](#ne-project-ide-h) — プロジェクトを IDE で開く
- [`ne/project/messages.h`](#ne-project-messages-h) — ne_project が人に見せる文(英語と日本語)
- [`ne/project/project.h`](#ne-project-project-h) — ゲームのプロジェクト(作る・開く)
- [`ne/project/recent.h`](#ne-project-recent-h) — 最近開いたプロジェクト

<a id="ne-project-build-h"></a>

## `ne/project/build.h`

プロジェクトのビルドと起動(Windows だけ)。

build(): Visual Studio を探し(vswhere)、開発者の環境(vcvars64.bat)で cmake --preset <プリセット> -B <build_folder()> と cmake --build <build_folder()> を動かす。出力は行ごとに受け取るか、そのままコンソールへ流す。止められる。起動する実行ファイルは、CMake が書き出したもの(雛形の CMakeLists.txt の ne_project_executable()。executable_path())。実行ファイルはゲームとエディタの 2 つ(executable_kind)。background_build はビルド(と起動)を別のスレッドで動かす。

### `ne::project::configuration`(列挙)

```cpp
enum class configuration
```

ビルドの構成

- `debug` — デバッグ(最適化なし)
- `release` — リリース(最適化あり)

### `ne::project::executable_kind`(列挙)

```cpp
enum class executable_kind
```

起動する実行ファイルの種類(ゲームかエディタ)

- `game` — ne_project_executable( <target> )
- `editor` — ne_project_executable( <target> EDITOR )

### `ne::project::line_splitter`(クラス)

```cpp
class line_splitter
```

届いたバイト列を行に分けて sink に渡す(\n か \r\n で区切る。途中で切れて届いた行はつなぐ。最後の行は flush())

- `explicit line_splitter( output_sink sink )` — 行を受け取る関数を受け取って作る
- `void feed( std::string_view bytes )` — 届いたバイト列を足す(区切りまでの行を sink に渡す)
- `void flush()` — 残っている最後の行を渡す

### `ne::project::line_kind`(列挙)

```cpp
enum class line_kind
```

ビルドの出力の 1 行の種類(ランチャーが色を分け、数える)。MSVC・clang・CMake・ninja の書き方を見る

- `normal` — 普通の行
- `note` — background_build の区切り(--- で始まる)
- `warning` — 警告の行(「: warning」「CMake Warning」を含む)
- `error` — 「: error」「: fatal error」「CMake Error」「FAILED:」

### `ne::project::build_progress`(構造体)

```cpp
struct build_progress
```

ninja の進み具合(行の先頭の [done/total])

- `u32 done = 0` — 終わった数
- `u32 total = 0` — 全体の数
- `float fraction() const noexcept` — 終わった割合(0〜1。全体が 0 なら 0)

### `ne::project::build_options`(構造体)

```cpp
struct build_options
```

ビルドの設定(フォルダ・構成・起動するもの)

- `output_sink output` — 出力の行を受け取る関数(空なら、このプロセスのコンソールへそのまま流す)
- `std::stop_token stop` — 止めると cmake を終わらせ、build() は「止めました」のエラーを返す

### `ne::project::background_build`(クラス)

```cpp
class background_build final : non_copyable
```

ビルド(と、成功したら起動)を別のスレッドで動かす(ランチャーとエディタ)。出力は行ごとにためて take_output() で引き取る。最後に結果の行(「ビルドしました」・失敗の理由など)を足してから finished() になる。壊すと止めて待つ

- `background_build( project_info target, configuration config, const messages& texts, std::optional<executable_kind> after = std::nullopt )` — texts: 出力に足す行とエラーの文の言語。after: ビルドに成功したら起動する実行ファイル(launch()。待たない)。無ければビルドだけ
- `void stop()` — 止める(finished() になるのは少し後)
- `bool finished() const noexcept` — ビルド(と起動)が終わった
- `bool succeeded() const noexcept` — 成功した(finished() の後に意味がある)
- `std::vector<std::string> take_output()` — 前に引き取った後に届いた出力の行

### 関数・定数・型の別名・マクロ

- `std::string_view preset_name( configuration config ) noexcept` — windows-debug / windows-release(雛形の CMakePresets.json)
- `std::filesystem::path build_folder( const project_info& info, configuration config )` — ビルドのフォルダ(<プロジェクトのフォルダ>/out/build/<プリセット>)
- `result<std::filesystem::path> executable_path( const project_info& info, configuration config, executable_kind kind = executable_kind::game, const messages& texts = {} )` — ビルドした実行ファイル。構成のときに CMake が書き出した <build_folder()>/ne_project/<Debug|Release>/executable.txt(エディタは editor_executable.txt)を読む
- `using output_sink = std::function<void( std::string_view line )>` — ビルドの出力の 1 行(UTF-8。改行は含まない)を受け取る。build() を呼んだスレッドで呼ぶ
- `line_kind classify_line( std::string_view line ) noexcept` — ビルドの出力の 1 行の種類を見分ける
- `std::optional<build_progress> parse_progress( std::string_view line ) noexcept` — 「[n/m]」で始まる行から進み具合を読む(始まらなければ無し)
- `result<int> build( const project_info& info, configuration config, const messages& texts, const build_options& options = {} )` — ビルドする。戻り値は cmake の終了コード(0 なら成功)。Visual Studio が無いなどで動かせなければエラー。texts はエラーの文の言語。cl と link の出力の言語もこれに合わせる(VSLANG。Visual Studio にその言語が入っていなければ、入っている言語)
- `result<int> run( const project_info& info, configuration config, executable_kind kind = executable_kind::game, const messages& texts = {} )` — ビルドしてから kind の実行ファイルを起動し、終わるまで待つ。戻り値はその終了コード(ビルドに失敗したらビルドの終了コード)
- `result<void> launch( const std::filesystem::path& executable, const messages& texts = {} )` — 実行ファイルを起動し、待たずに戻る(ランチャーがゲームとエディタを開く)。コンソールのアプリでもコンソールの画面は出さない

<a id="ne-project-icon-h"></a>

## `ne/project/icon.h`

ゲームのアイコン(.ico)。プロジェクトの icon/app.ico に置き、ゲームの実行ファイルに埋め込む(ne_add_icon())。ランチャーのプロジェクト一覧にも出す。

- 画像は image::rgba8(sRGB の色、不透明度は掛けていない。大きさの変更などは ne/core/image.h)
- 書く .ico は icon_sizes の大きさを全部持つ。256 は PNG、それより小さいものは 32bit の BMP(Windows の作法)
- 読むのは PNG・JPEG・BMP・TGA・GIF(1 枚目)と .ico(32bit の BMP か PNG の項目)

### 関数・定数・型の別名・マクロ

- `inline constexpr std::array<u32, 8> icon_sizes = { 16, 20, 24, 32, 40, 48, 64, 256 }` — アイコンに入れる大きさ(ピクセル)
- `inline constexpr std::string_view icon_file = "icon/app.ico"` — プロジェクトの中のアイコンのファイル
- `inline constexpr u32 max_icon_source_size = 8192` — 読むアイコンの画像の幅と高さの上限(ピクセル)
- `std::span<const std::byte> default_icon() noexcept` — ne の既定のアイコン(tools/icons/ne.ico。ne_project に埋め込んである)
- `result<image::rgba8> decode_image( std::span<const std::byte> data, u32 preferred = 0, const messages& texts = {} )` — 画像か .ico を読む(.ico なら preferred 以上で一番小さい項目。無ければ一番大きいもの。0 なら一番大きいもの)
- `result<image::rgba8> load_image( const std::filesystem::path& path, u32 preferred = 0, const messages& texts = {} )`
- `result<std::vector<std::byte>> encode_icon( const image::rgba8& source, const messages& texts = {} )` — 画像から .ico を作る(正方形でなければ透明の余白を足す。縮めるのは image::color_resize())

<a id="ne-project-ide-h"></a>

## `ne/project/ide.h`

プロジェクトのフォルダを IDE で開く(Windows だけ)。起動したらすぐ返す(待たない)。

- Visual Studio: vswhere で C++ のツールのある最新の Visual Studio の devenv.exe を探し、フォルダとして開く(CMakePresets.json を読んで構成し、そのままビルド・デバッグできる)
- VS Code: PATH の code(bin\code.cmd)の 1 つ上の Code.exe、無ければ既定の置き場(使う人ごと・全員)の Code.exe。CMakePresets.json は CMake Tools の拡張機能が読む

### `ne::project::ide`(列挙)

```cpp
enum class ide : u8
```

開く IDE

- `visual_studio` — Visual Studio
- `vscode` — Visual Studio Code

### 関数・定数・型の別名・マクロ

- `std::string_view ide_name( ide which ) noexcept` — IDE の表示の名前(Visual Studio / VS Code)
- `std::wstring quote_argument( std::wstring_view argument )` — 引数を 1 つ引用符で囲む(CommandLineToArgvW の決まり: 中の " は \"、引用符の直前に来る \ は 2 つにする。"C:\" が閉じなくならないように)
- `std::wstring ide_command_line( const std::filesystem::path& executable, const std::filesystem::path& folder )` — 起動する 1 行: "<実行ファイル>" "<フォルダ>"
- `result<std::filesystem::path> find_ide( ide which, const messages& texts = {} )` — IDE の実行ファイル(見つからなければ、入れ方か設定で変えるよう添えたエラー)
- `result<void> open_in_ide( const project_info& info, ide which, const messages& texts )` — プロジェクトのフォルダを which の IDE で開く

<a id="ne-project-messages-h"></a>

## `ne/project/messages.h`

ne_project が人に見せる文(ビルドの状態の行とエラー)。言語ごとの表(英語と日本語)を持ち、言語を選んで引く。ランチャーは今の言語で作り、ライブラリの関数に渡す。表の無い言語は英語(ランチャーの text_catalog と同じ選び方)。

```cpp
const project::messages texts( "ja" );
texts.format( project::message_id::build_started, name, preset );   // "--- my_game: ビルドします(windows-release)"
```

### `ne::project::message_id`(列挙)

```cpp
enum class message_id : u16
```

文の種類。コメントの「引数」は format() に渡す値の順

- `build_started` — ビルドを始めた行(引数: 名前、プリセット。先頭は "---" で、classify_line() が区切りの行とみなす)
- `build_succeeded` — ビルドに成功した
- `build_failed` — ビルドに失敗した(引数: 終了コード)
- `build_stopped` — ビルドを止めた
- `launched` — 実行ファイルを起動した(引数: 実行ファイルの名前)
- `executable_record_missing` — 実行ファイルの記録が無い(引数: 記録のファイル)
- `executable_record_empty` — 実行ファイルの記録が空(引数: 記録のファイル)
- `executable_missing` — 実行ファイルが無い(引数: 実行ファイル)
- `launch_failed` — 起動できない(引数: 実行ファイル、エラーコード)
- `vcvars_missing` — vcvars64.bat が無い(引数: そのパス)
- `job_failed` — ジョブを作れない(引数: エラーコード)
- `pipe_failed` — 出力のパイプを作れない(引数: エラーコード)
- `process_failed` — プロセスを起動できない(引数: エラーコード)
- `build_windows_only` — ビルドは Windows だけ
- `run_windows_only` — 実行は Windows だけ
- `launch_windows_only` — 起動は Windows だけ
- `program_files_missing` — 環境変数 ProgramFiles(x86) が無い
- `vswhere_missing` — vswhere.exe が無い(Visual Studio が入っていない)
- `vswhere_failed` — vswhere.exe を動かせない
- `visual_studio_missing` — C++ のツールのある Visual Studio が無い
- `visual_studio_windows_only` — Visual Studio を探すのは Windows だけ(引数: 探した値)
- `vscode_missing` — VS Code が無い
- `visual_studio_hint` — Visual Studio が無いときに、VS Code も選べると添える(引数: 無い理由)
- `devenv_missing` — devenv.exe が無い(引数: そのパス)
- `ide_launch_failed` — IDE を起動できない(引数: IDE の名前、実行ファイル、エラーコード)
- `ide_windows_only` — IDE で開くのは Windows だけ(引数: IDE の名前)
- `list_separator` — 知らない値のエラーに添える一覧の区切り(「・」か ", ")
- `font_missing` — フォントが無い(引数: フォントのファイル)
- `unknown_module` — 知らない追加モジュール(引数: id、使える id の一覧)
- `unknown_language` — 知らない言語(引数: タグ、使えるタグの一覧)
- `no_language` — ゲームの言語を 1 つも選んでいない
- `invalid_name` — プロジェクトの名前に使えない字がある(引数: 名前)
- `not_folder` — フォルダではない(引数: パス)
- `folder_not_empty` — フォルダが空ではない(引数: フォルダ)
- `folder_create_failed` — フォルダを作れない(引数: フォルダ、理由)
- `file_write_failed` — ファイルを書けない(引数: ファイル)
- `font_copy_failed` — フォントをコピーできない(引数: ファイル、理由)
- `not_project` — ne のプロジェクトではない(引数: project.nproj の名前、フォルダ)
- `invalid_project_name` — project.nproj の name が正しくない(引数: project.nproj のパス、name の値)
- `image_unreadable` — 画像として読めない
- `image_too_large` — 画像が大きすぎる(引数: 幅、高さ、上限)
- `image_decode_failed` — 画像を展開できない
- `image_open_failed` — 画像のファイルを開けない(引数: ファイル)
- `image_error_in_file` — 画像のエラーにファイルを添える(引数: 理由、ファイル)
- `ico_header_broken` — .ico の画像の見出しが壊れている
- `ico_format_unsupported` — .ico の画像の形式に対応していない(引数: ビット数)
- `ico_data_short` — .ico の画像のデータが足りない
- `ico_directory_broken` — .ico の目次が壊れている
- `ico_no_image` — .ico に読める画像が無い
- `icon_image_empty` — アイコンにする画像が空
- `icon_png_failed` — アイコンの PNG を作れない
- `count` — 種類の数(番兵)

### `ne::project::messages`(クラス)

```cpp
class messages
```

- `static constexpr std::array<std::string_view, 2> languages = { "en", "ja" }`
- `using localized = std::array<std::string_view, languages.size()>` — 言語ごとの 1 つの文(languages の順)
- `messages() = default` — 英語
- `explicit messages( std::string_view language_tag )` — language_tag は BCP 47 のタグ。詳しいタグから順に短くして(ne::language_fallbacks())表のある言語を探し、無ければ英語
- `std::string_view language() const noexcept` — 選んだ表の言語("en" か "ja")
- `std::size_t column() const noexcept` — 選んだ表の列(languages の番号)
- `std::string_view text( message_id id ) const noexcept`
- `std::string_view choose( const localized& per_language ) const noexcept` — 選んだ言語の文
- `template <class... Args> std::string format( message_id id, const Args&... args ) const` — テキストを std::format の書き方として使う({} を埋める)

<a id="ne-project-project-h"></a>

## `ne/project/project.h`

ne のゲームのプロジェクト(ランチャーが使う。テストは画面なしで確認する)。

- create(): フォルダに雛形(tools/project/templates/game。CMakeLists.txt が FetchContent で ne を入れる)を書き出す。書き出したファイルはプロジェクトの物(自由に直してよい)。置き換えるのは {{name}}・{{engine}}・{{engine_version}}・{{languages}}(ja, en)・{{language_strings}}("ja", "en")・{{modules}}(physics, nav)と、選んだ追加モジュールの行({{module_includes}}・{{module_list}}・{{module_libraries}}。下の module_options())と {{guid:<キー>}}(プロジェクトごとに新しい GUID。同じキーはどのファイルでも同じ値: 雛形の .nmeta と、それを指すシーンのファイルを合わせる)と、雛形の言葉 {{text:<キー>}}(シーンのエンティティの名前など。create() に渡した messages の言語。同じキーはどのファイルでも同じ値なので、ゲームのコードもシーンと同じ名前で探せる)だけ。
- open(): プロジェクトのフォルダ(project.nproj を持つ)を読む。
- default_engine() など: この ne_project をビルドした ne の値。

ビルドと起動は ne/project/build.h、最近のプロジェクトは ne/project/recent.h、アイコンは ne/project/icon.h。人に見せる文(エラーとビルドの状態の行)の言語は、関数に渡す messages で選ぶ(ne/project/messages.h。エントリポイントの create()・open()・build()・background_build・open_in_ide() は必ず渡す。ほかの関数(normalize_modules() など)は省略でき、省略すると英語)。

### `ne::project::engine_git`(構造体)

```cpp
struct engine_git
```

ne の入れ方: 公開した ne(Git の URL とバージョンのタグ)か、手元の ne のフォルダ

- `std::string repository` — ne の Git のリポジトリの URL
- `std::string tag` — バージョンのタグ

### `ne::project::engine_folder`(構造体)

```cpp
struct engine_folder
```

手元の ne のフォルダ

- `std::filesystem::path folder` — ne のフォルダ

### `ne::project::project_desc`(構造体)

```cpp
struct project_desc
```

新しいプロジェクトの設定(名前・フォルダ・ne の入れ方・モジュール)

- `std::string name` — CMake のターゲットと実行ファイルの名前(valid_name())
- `engine_source engine` — ne の入れ方
- `std::vector<std::string> languages = { "en" }` — ゲームが対応する言語(ne/core/language_catalog.h の表のタグ。1 つ以上)。assets/fonts には、その字を出すのに要るフォント(Noto Sans と、要る CJK のフォント)を入れ、project.nproj に残す
- `std::vector<std::string> modules` — 追加モジュール(module_options() の id)。雛形のコードがモジュールを足し、CMake がそのライブラリをリンクする
- `std::filesystem::path icon` — ゲームのアイコンにする画像(ne/project/icon.h が読めるもの)。空なら ne の既定のアイコン。icon/app.ico にして置く

### `ne::project::module_option`(構造体)

```cpp
struct module_option
```

選べる追加モジュール(並びは表の順。雛形にもこの順で入る)

- `std::string_view id` — "physics" など(project.nproj に残す)
- `std::string_view header` — 雛形の game.cpp が読むヘッダー
- `std::string_view type` — runtime_desc::modules に足すもの(ne::app::physics_module)
- `std::string_view library` — ゲームがリンクする CMake のターゲット(そのヘッダーを使うため)
- `std::string_view comment` — 雛形の行に付ける説明
- `std::string_view requires_module` — 一緒に要るモジュールの id(無ければ空)

### `ne::project::template_file`(構造体)

```cpp
struct template_file
```

雛形のファイル(exe に埋め込んである。path は雛形のフォルダからの相対パス)

- `std::string_view path` — 雛形のフォルダからの相対パス
- `std::string_view data` — ファイルの中身

### `ne::project::template_guids`(クラス)

```cpp
class template_guids
```

雛形の {{guid:<キー>}} の値。1 つのプロジェクトを作る間、同じキーには同じ GUID(初めてのキーなら作る)

- `std::string_view get( std::string_view key )` — キーの GUID(初めてのキーなら作る)

### `ne::project::project_info`(構造体)

```cpp
struct project_info
```

開いたプロジェクトの情報

- `std::filesystem::path folder` — プロジェクトのフォルダ
- `std::string name` — プロジェクトの名前
- `std::string engine_version` — 作ったときの ne のバージョン
- `std::vector<std::string> languages` — ゲームが対応する言語(作ったときに選んだもの)
- `std::vector<std::string> modules` — 追加モジュール(作ったときに選んだもの。無ければ空)
- `std::filesystem::path icon` — icon/app.ico(無ければ空。アイコンを持つ前に作ったプロジェクト)

### 関数・定数・型の別名・マクロ

- `using engine_source = std::variant<engine_git, engine_folder>` — ne の入れ方(Git かフォルダ)
- `std::span<const module_option> module_options() noexcept` — 選べる追加モジュール(アニメーション・物理など)の一覧
- `const module_option* find_module_option( std::string_view id ) noexcept` — id の追加モジュールを探す(無ければ nullptr)
- `result<std::vector<std::string>> normalize_modules( std::span<const std::string> modules, const messages& texts = {} )` — 表の順に並べ、同じものは 1 つにし、一緒に要るものを足す。知らない id はエラー(空はよい)
- `bool valid_name( std::string_view name ) noexcept` — プロジェクトの名前として使える(英字で始まり、英数字・_・- だけ)
- `result<std::vector<std::string>> normalize_languages( std::span<const std::string> languages, const messages& texts = {} )` — 言語を確認、表の綴りにする("zh-hans" → "zh-Hans"。同じものは 1 つに)。空か、知らない言語があればエラー
- `result<void> create( const std::filesystem::path& folder, const project_desc& desc, std::string_view engine_version, const std::filesystem::path& fonts, const messages& texts )` — 雛形を書き出し、fonts(フォントのファイルのあるフォルダ)から assets/fonts へ、desc.languages に要るフォントをコピーし、アイコン(desc.icon)を icon/app.ico に書く。フォルダは無いか空であること(あれば作る)。空でないか、言語が正しくないか、フォントが足りないか、アイコンの画像が読めなければ失敗して何も書かない
- `std::span<const template_file> templates() noexcept` — 雛形のファイルの一覧
- `std::string render_template( std::string_view text, const project_desc& desc, std::string_view engine_version, template_guids& guids, const messages& texts )` — {{name}} などを置き換える(知らない {{…}} はそのまま)。雛形の言葉 {{text:<キー>}} は texts の言語にする
- `inline constexpr std::string_view project_file_name = "project.nproj"` — プロジェクトのファイルの名前
- `result<project_info> open( const std::filesystem::path& folder, const messages& texts )`
- `engine_source default_engine()` — この ne_project をビルドした ne(CMake が決めた値。installation.cpp) NE_PROJECT_GIT_REPOSITORY があればその URL とバージョンのタグ、無ければ ne のフォルダ
- `std::string_view engine_version() noexcept` — この ne のバージョン

<a id="ne-project-recent-h"></a>

## `ne/project/recent.h`

最近開いたプロジェクト(ランチャーの一覧)。

### 関数・定数・型の別名・マクロ

- `inline constexpr std::size_t recent_limit = 10` — 最近開いたプロジェクトのフォルダ(新しい順。同じものは 1 つ。最大 recent_limit 個)。ファイルは UTF-8 で 1 行に 1 つ
- `std::vector<std::filesystem::path> load_recent( const std::filesystem::path& file )` — 最近開いたプロジェクトの一覧を読む(無いか読めなければ空)
- `result<void> save_recent( const std::filesystem::path& file, std::span<const std::filesystem::path> folders )` — 最近開いたプロジェクトの一覧を書く
- `std::vector<std::filesystem::path> add_recent( std::span<const std::filesystem::path> folders, const std::filesystem::path& folder )` — folder を一覧の先頭にする(あれば前へ移す)
