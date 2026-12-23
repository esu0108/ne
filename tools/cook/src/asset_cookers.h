#pragma once

// アセットの種類ごとの変換と、その共通の手順(src だけが読む)。
// エントリポイント(種類の振り分け、マニフェスト)と共通の手順は cook.cpp、モデルは cook_model.cpp、
// 1 つのファイルから1つのアセットを作るもの(音、フォント、スタイルシート、UI、シーン、DDGI)は cook_files.cpp、環境は cook_environment.cpp。

#include "ne/cook/cook.h"

#include "meta_store.h"

#include "ne/core/function_ref.h"

#include <cstddef>
#include <filesystem>
#include <optional>
#include <initializer_list>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ne::cook::detail
{
    // 変換の結果が変わったら上げる(全アセットが変換し直される)
    inline constexpr u64 cook_version = 1;

    using meta_defaults = std::span<const std::pair<std::string_view, std::string_view>>;

    // 変換するアセット: メタファイルと、出力のファイル・前回のキーの場所
    struct asset_job
    {
        asset::meta_file meta;
        cooked_asset out;                     // id・種類・出力のファイル名・元ファイルの名前は決めてある
        std::filesystem::path output_path;    // <output_dir>/<GUID><拡張子>
        std::filesystem::path key_path;       // <output_dir>/.cache/<GUID>.key
    };

    // メタファイルを読み(無ければ作り)、変換するアセットを決める。種類は拡張子から(ne/asset/source_types.h)
    result<asset_job> begin_asset( const std::filesystem::path& source, const cook_options& options, std::string_view extension,
                                   meta_defaults defaults = {} );
    // 変更検出のキー: 変換処理と形式のバージョン、メタファイル、元ファイルの中身(複数のファイルなら順に)
    std::string content_key( u64 format_version, const asset::meta_file& meta, std::initializer_list<std::span<const std::byte>> files );
    std::string to_hex( u64 value );
    // 出力があり、キーが前回と同じ(force なら常に false)。キーの2行目は変換に使うツールのバージョン(cook_single_file の tool_version):
    // key が1行なら2行目は見ない(ツールが無い環境では確認できないので、前の結果を使う)
    bool is_up_to_date( const asset_job& cook_job, std::string_view key, const cook_options& options );
    // 出力を書き、最後にキーを書く(キーがあれば変換は終わっている)
    result<void> write_cooked( const asset_job& cook_job, std::span<const std::byte> file, std::string_view key );
    // 子アセットの一覧(変換を省略したときにマニフェストへ書くため、.cache/<GUID>.sub に保存する)
    std::filesystem::path sub_assets_path_of( const asset_job& cook_job, const cook_options& options );
    std::string serialize_sub_assets( const std::vector<cooked_asset>& subs );
    std::vector<cooked_asset> parse_sub_assets( std::string_view text );
    // キーが前回と同じで、出力も子アセットもそろっていれば、前回の子アセットの一覧を job.out に入れて true
    bool reuse_cooked( asset_job& cook_job, const std::filesystem::path& sub_assets_path, std::string_view key, const cook_options& options );
    // 子アセットの GUID: 親の GUID と salt から決める(変換し直しても変わらない)
    guid derived_guid( const guid& base, u64 salt );

    // 1 つのバイナリの元ファイルから 1 つのファイルを作る変換の、種類ごとの部分(作ったファイルと、ログに足す説明)
    struct built_file
    {
        std::vector<std::byte> bytes;
        std::string summary;
    };
    using build_function = function_ref<result<built_file>( const asset_job& job, std::span<const std::byte> source )>;
    // その共通の手順: メタファイル → 元ファイルを読む → 変換し直すかの判定(元ファイルと形式のバージョン format_version)→ build → 書く → ログ。
    // build のエラーには元ファイルの名前を前に付ける。
    // tool_version: 変換に使うツールのバージョン(環境のベイクのシェーダーなど)。あれば前回と違うとき変換し直す。無ければ確認しない
    result<cooked_asset> cook_single_file( const std::filesystem::path& source, const cook_options& options, std::string_view extension,
                                           u64 format_version, meta_defaults defaults, build_function build,
                                           std::optional<u64> tool_version = std::nullopt );

    // 進み具合を知らせる(cook_options::progress があれば)
    inline void report( const cook_options& options, cook_stage stage, float fraction )
    {
        if( options.progress )
        {
            options.progress( { .fraction = fraction, .stage = stage } );
        }
    }

    // 種類ごとの変換
    result<cooked_asset> cook_model( const std::filesystem::path& source, const cook_options& options );         // glTF・FBX → .nmesh(+ 子アセットのスケルトン・アニメーション)
    result<cooked_asset> cook_sound( const std::filesystem::path& source, const cook_options& options );         // → .nsound
    result<cooked_asset> cook_font( const std::filesystem::path& source, const cook_options& options );          // → .nfont
    result<cooked_asset> cook_style_sheet( const std::filesystem::path& source, const cook_options& options );   // .nss → .nss
    result<cooked_asset> cook_markup( const std::filesystem::path& source, const cook_options& options );        // .nui → .nui
    result<cooked_asset> cook_strings( const std::filesystem::path& source, const cook_options& options );       // .ntxt → .ntxt
    result<cooked_asset> cook_nav_mesh( const std::filesystem::path& source, const cook_options& options );      // .nnav → .nnav
    result<cooked_asset> cook_scene( const std::filesystem::path& source, const cook_options& options );         // .nscene → .nscene
    result<cooked_asset> cook_pipeline( const std::filesystem::path& source, const cook_options& options );      // .nrp → .nrp
    result<cooked_asset> cook_runtime_settings( const std::filesystem::path& source, const cook_options& options );   // .nrs → .nrs
    result<cooked_asset> cook_input_map( const std::filesystem::path& source, const cook_options& options );     // .ninput → .ninput
    result<cooked_asset> cook_material( const std::filesystem::path& source, const cook_options& options );      // .nmat → .nmat
    result<cooked_asset> cook_texture( const std::filesystem::path& source, const cook_options& options );       // 画像 → .ntex
    result<cooked_asset> cook_environment( const std::filesystem::path& source, const cook_options& options );   // HDR のパノラマ → .nibl
    result<cooked_asset> cook_ddgi( const std::filesystem::path& source, const cook_options& options );          // .nddgi → インデックス + ブリック(.nddgibrick)
    result<cooked_asset> cook_lightmaps( const std::filesystem::path& source, const cook_options& options );     // .nlmap → .nlmap(向きを BC7 に)
    result<cooked_asset> cook_irradiance_volume( const std::filesystem::path& source, const cook_options& options );   // .nirvol → .nirvol(そのまま)
}
