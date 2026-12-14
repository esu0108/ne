#pragma once

// アセットの元ファイルとフォルダの名前を変える・動かす・消す(ファイルシステムの操作だけ。一覧と画面は asset_operations)。
//
// - 元ファイルとメタファイル(.nmeta)を一緒に動かす(GUID は変わらない。GUID で引いているものはそのまま)
// - 動かした後、.nui の <stylesheet src>(.nui からの相対パス)のうち、動いた .nss を指すものと、動いた .nui のものを
//   新しい場所からの相対パスに書き換える(markup のパーサが読んだ位置を書き換える。引用符はそのまま)
// - 元ファイルの名前で引いているもの(ゲームのコードの find_asset() など)は書き換えない
// - 消す: その場では消さない。move_asset_paths() で退避のフォルダへ動かし、戻すときも同じ関数で戻す(asset_operations)。
//   変換済みのファイルは次のビルドまで残る
// - 新しい元ファイル(新規作成・取り込み)には write_new_meta() で新しいメタファイルを書く
// - 失敗: ne::error の code が asset_file_error、message が対象の名前(io なら OS の理由を添える)。テキストはエディタのテキストの表で作る

#include "asset_path.h"
#include "ne/asset/asset_database.h"
#include "ne/asset/texture_format.h"
#include "ne/core/result.h"
#include "ne/core/types.h"

#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ne::editor
{
    enum class asset_file_error : i32
    {
        unknown = 0,
        no_source_root,   // 元ファイルの置き場が分からない
        invalid_name,     // 使えない名前
        same_place,       // 同じ名前・同じ場所
        exists,           // 行き先に同じ名前がある
        missing,          // 元が無い
        root_folder,      // ルートのフォルダは変えない
        unsupported,      // 取り込めない(変換できない種類・フォルダ・置き場の外を指すもの)
        io,               // ファイルシステムが断った
    };

    asset_file_error asset_file_error_of( const ne::error& failure ) noexcept;

    struct moved_assets
    {
        asset_moves moves;
        std::vector<std::string> rewritten;   // <stylesheet src> を書き換えた .nui(新しい場所)
    };

    class stylesheet_index;

    // dir の中の空いている名前(name か "stem (2).ext"、"stem (3).ext" …。そのものかメタファイルがあれば使えない)。無ければ空
    std::optional<std::string> free_file_name( const std::filesystem::path& dir, const std::filesystem::path& name );

    // 元ファイル file(source はその元ファイルの置き場からの名前)の新しいメタファイル(新しい GUID。種類は拡張子から)を書く。
    // settings は変換の設定(テクスチャの usage など)。一覧に足す項目(path は空: 変換待ち。エディタがその場で変換して埋める)。
    // 変換できない拡張子なら unsupported
    using meta_settings = std::span<const std::pair<std::string_view, std::string_view>>;
    result<asset::asset_entry> write_new_meta( const std::filesystem::path& file, std::string_view source, meta_settings settings = {} );

    // ベイクした元ファイル file(source_root の中)に bytes を書き(置き換えは一度に)、メタファイルが無ければ新しく書く。
    // 同じファイルを書き直すなら前の GUID のまま(シーンから引いているものはそのまま指せる)。戻り値はその GUID。
    // 変換はしない(呼ぶ側が頼む)。ライトマップ(.nlmap)と環境マップの撮影(.hdr)が使う
    result<guid> write_baked_source( const std::filesystem::path& file, std::string_view source, std::span<const std::byte> bytes );

    // 画像の名前から推測したテクスチャの用途(名前の語に normal・nrm・n → normal、orm・roughness・metallic・metal → orm、
    // emissive・emission → emissive、ほかは base_color。語は英数字の続き。大文字と小文字は区別しない)
    asset::texture_format::usage guess_texture_usage( const std::filesystem::path& file );

    // 元ファイル(とメタファイル)を from から to へ(フォルダが無ければ作る)。rename・move はこれを使う。
    // index があれば <stylesheet src> を直す .nui をそれで探す(無ければ全部の .nui を読む)
    result<moved_assets> relocate_asset_file( const std::filesystem::path& source_root, std::string_view from, std::string_view to,
                                              stylesheet_index* index = nullptr );
    // フォルダを from から to へ(中のアセットは全部動く。moves に中の元ファイルが全部入る)
    result<moved_assets> relocate_asset_folder( const std::filesystem::path& source_root, std::string_view from, std::string_view to,
                                                stylesheet_index* index = nullptr );
    // from_root の下の paths(元ファイルならメタファイルも、フォルダなら中ごと)を to_root の下の同じ名前へ動かす(退避と、退避から戻す)。
    // 先に全部確認する(無い・行き先にある・置き場が分からないなら何も動かさない)。途中で失敗したら動かした分を戻す
    result<void> move_asset_paths( const std::filesystem::path& from_root, const std::filesystem::path& to_root, const std::vector<std::string>& paths );

    // 名前を変える(同じフォルダの中で)。new_name に拡張子が無ければ元の拡張子を付ける
    result<moved_assets> rename_asset_file( const std::filesystem::path& source_root, std::string_view source, std::string_view new_name );
    // 別のフォルダへ(名前は同じ。folder は "" ならルート)
    result<moved_assets> move_asset_file( const std::filesystem::path& source_root, std::string_view source, std::string_view folder );

    // フォルダ: parent の中に new_folder(あれば _2 …)を作る。作ったフォルダの相対パス
    result<std::string> create_asset_folder( const std::filesystem::path& source_root, std::string_view parent );
    // 名前を変える(中のアセットは全部動く。moves に中の元ファイルが全部入る)
    result<moved_assets> rename_asset_folder( const std::filesystem::path& source_root, std::string_view folder, std::string_view new_name );

    // moves の後に、source_root の下の .nui の <stylesheet src> を直す。書き換えた .nui
    std::vector<std::string> rewrite_stylesheet_references( const std::filesystem::path& source_root, const asset_moves& moves,
                                                            stylesheet_index* index = nullptr );
    // 1 つの .nui の文字を直す(old_markup_name は動く前の名前、markup_name は動いた後の名前)。変えなければ同じ文字
    std::string rewrite_stylesheet_sources( std::string_view text, std::string_view old_markup_name, std::string_view markup_name, const asset_moves& moves );
}
