#pragma once

// アセットの変換(cook)。コマンドラインツール ne_cook と、エディタ(取り込んだもの・新規作成したものをその場で変換する)が使う。
//
// - 環境(HDR のパノラマ .hdr / .exr)は cook_options::environment で変換する(GPU を使う。無ければ失敗する。
//   変更が無く変換を省略できるときは要らない)
// - 元ファイル(glTF・FBX など)の隣にメタファイル(<元ファイル>.nmeta)を置き、GUID と変換設定を保存する。
//   メタファイルが無ければ作成する。メタファイルは元ファイルと一緒にバージョン管理する。
// - 画像(PNG・JPEG・TGA・BMP)は単体のテクスチャ(.ntex、種類 "texture")。用途はメタファイルの usage(base_color・normal・orm・emissive)。
// - モデル(glTF・FBX)は 1 つのメッシュ(.nmesh、種類 "mesh"。GUID はモデルのメタファイルのもの)。スケルトンとアニメーションは
//   子アセット(cooked_asset::sub_assets)として一緒に作る。マテリアルとテクスチャは取り込み(ne/cook/model_folder.h)で置いた
//   .nmat と画像で、それぞれ単体で変換する。
// - 進み具合: cook_options::progress を、変換のスレッドから段階ごとに呼ぶ(fraction は戻らず、変換できたら最後に 1)。
// - 出力は <output_dir>/<GUID>.<拡張子>。元ファイル・メタファイル・変換処理のバージョンが
//   前回と同じなら変換を省略する(<output_dir>/.cache/<GUID>.key で判定)。

#include "ne/asset/asset_database.h"
#include "ne/core/guid.h"
#include "ne/core/result.h"

#include <filesystem>
#include <functional>
#include <span>
#include <string_view>
#include <string>
#include <vector>

namespace ne::cook
{
    class environment_baker;

    // 変換の段階(今していること)
    enum class cook_stage : u8
    {
        read,        // 元ファイルを読んでいる
        animation,   // スケルトンとアニメーションを変換している
        build,       // メッシュ(LOD)・音を作っている
        write,       // 変換済みのファイルを書き出している
    };

    struct cook_progress
    {
        float fraction = 0.0f;   // 1 つの元ファイルの中の進み具合(0〜1)
        cook_stage stage = cook_stage::read;
    };

    struct cook_options
    {
        std::filesystem::path source_root;   // 元ファイルのフォルダ(一覧に書く相対パスの基準)
        std::filesystem::path output_dir;
        bool force = false;                  // キャッシュを無視して必ず変換する
        environment_baker* environment = nullptr;   // 環境のベイク(ne/cook/environment_baker.h。持たない)
        std::function<void( const cook_progress& )> progress;   // 進み具合を知らせる関数(変換のスレッドから呼ぶ。無ければ知らせない)
    };

    struct cooked_asset
    {
        guid id;
        std::string type;                    // アセットの種類("mesh" など)
        std::string output_file;             // 変換済みのファイル(output_dir からの相対パス)
        std::string source;                  // source_root からの相対パス(区切りは '/')
        bool skipped = false;                // 変わっていないので変換を省いた
        std::vector<cooked_asset> sub_assets;   // 一緒に作ったアセット(モデルのスケルトン・アニメーション、ライトプローブのブリック。source は "<元ファイル>#<名前>")
    };

    struct cook_summary
    {
        std::vector<cooked_asset> assets;
        u32 cooked = 0;
        u32 skipped = 0;
        u32 failed = 0;
    };

    // アセットを 1 つ変換する(エディタでの読み込み時など)
    result<cooked_asset> cook_asset( const std::filesystem::path& source, const cook_options& options );

    // 複数のアセットを変換し、成功したものを output_dir/asset_manifest.txt に書き出す(子アセットも項目にする)。
    // 1 つでも失敗した場合はマニフェストを書かない(次回のビルドで再実行させるため)。
    cook_summary cook_assets( std::span<const std::filesystem::path> sources, const cook_options& options );

    // 元ファイルの変換が読むファイル(元ファイル・メタファイル・モデルの .bin など)。ビルドの依存(ne_cook --depfile)に使う
    std::vector<std::filesystem::path> source_dependencies( const std::filesystem::path& source );

    // 変換したもの 1 つ(sub_assets は含まない)のマニフェストの項目(path は output_dir の下)
    asset::asset_entry manifest_entry( const cooked_asset& cooked, const std::filesystem::path& output_dir );
}
