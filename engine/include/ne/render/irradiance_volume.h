#pragma once

// 照度のボリューム(ディフューズの間接光)。光が変わらない場面で、静的な物を照らすライトマップと組み、動的な物とライトマップの無い物を
// 照らす(光が変わる場面は DDGI。ne/render/ddgi.h)。プローブはライトマップと同じ光から求めた SH L1(ne/interop/sh.h の sh_l1)を持ち、
// 静的な物の面の近くだけを細かくした疎な階層のブリックに並ぶ(形式は ne/asset/irradiance_volume_format.h、
// ブリックの並びは ne/interop/irradiance_volume.h)。
//
// - 置き方(place_irradiance_volume()): レベル 0 のブリック(一辺 4 × coarse_spacing)でボリュームを覆い、静的な物の範囲を
//   surface_distance だけ広げた箱にかかるブリックを、間隔が fine_spacing になるまで 8 つに分ける。ボリュームにかからない子は値を持たない。
//   葉のブリックが max_bricks を超えるときは、そこから先のレベルに分けない(ログに出す)。
// - 引き方(irradiance_volume_layout::find()): レベル 0 の表から子をたどり、位置を含む葉のブリックと、その中のプローブの単位の位置を返す。
// - CPU で読む(irradiance_volume_data::sample()): ブリックの中の 8 つのプローブを三線形で混ぜて、法線の照度 ÷ π にする。
// - ベイク(ne.lightmaps。ne/render/lightmaps.h): エディタが irradiance_probe_set_of() で同じ位置のプローブ(ブリックの縁)を 1 つに
//   まとめてベイクを頼み、届いた値を finish_irradiance_volume() で .nirvol の値にする。物の中のプローブ(最初に裏から当たった経路が
//   多いもの)は使わず、ブリックの中の隣の使えるプローブの平均で埋める。
// - 描画(ne.irradiance_volume): view.parameters の irradiance_volumes の読み終わったボリュームを GPU に置き(アトラスと参照の表。
//   ne/interop/irradiance_volume.h)、スロット irradiance_volumes に書く。ne.lighting がライトマップの無いピクセルのディフューズの
//   環境光をそこから読む(シェーダーは ne/irradiance_volume.hlsli)。使い方: シーンに scene::irradiance_volume を置き
//   (app::irradiance_volume_module)、パイプラインの after_opaque に ne.irradiance_volume を ne.lighting より前に置く。
// - ボリュームは、ベイクしたときの配置(irradiance_volume_data::world)に描く。値はその場所の光なので、エンティティを動かしても
//   ついて行かない(ベイクし直す。エディタは、配置や形がベイクしたときと違うボリュームの枠を別の色で描く)。

#include "ne/asset/asset.h"
#include "ne/asset/file_assets.h"
#include "ne/asset/irradiance_volume_format.h"
#include "ne/core/guid.h"
#include "ne/core/math.h"
#include "ne/core/result.h"
#include "ne/core/types.h"

#include "ne/interop/sh.h"

#include <glm/glm.hpp>

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace ne::render
{
    // ボリュームの形(scene::irradiance_volume と、そのエンティティの配置から作る)
    struct irradiance_volume_shape
    {
        glm::mat4 world = glm::mat4( 1.0f );               // ローカルからワールドへ
        glm::vec3 size = glm::vec3( 16.0f, 8.0f, 16.0f );  // ローカルの [-size/2, size/2](メートル)
        float coarse_spacing = 8.0f;                       // レベル 0 のプローブの間隔(メートル)
        float fine_spacing = 1.0f;                         // 一番細かいレベルのプローブの間隔(メートル。coarse_spacing を 2 の累乗で割った値に丸める)
        float surface_distance = 2.0f;                     // 静的な物からこの距離(メートル)以内のブリックを細かくする
    };

    // レベルの数(1 + log2( coarse_spacing ÷ fine_spacing ) を四捨五入したもの。1〜max_levels)
    u32 irradiance_volume_levels( float coarse_spacing, float fine_spacing ) noexcept;

    // 葉のブリックと、それをたどる表
    struct irradiance_volume_layout
    {
        glm::vec3 size = glm::vec3( 0.0f );
        float coarse_spacing = 0.0f;
        u32 levels = 0;
        glm::uvec3 top_counts = glm::uvec3( 0 );
        std::vector<u32> top;     // レベル 0 のブリックごとの参照
        std::vector<u32> nodes;   // ノードごとの 8 つの子の参照
        std::vector<asset::irradiance_volume_format::brick_info> bricks;

        // 位置を含む葉のブリック。position はブリックの中のプローブの単位の位置(0〜4)
        struct hit
        {
            u32 brick = 0;
            glm::vec3 position = glm::vec3( 0.0f );
        };

        float spacing( u32 level ) const noexcept;               // レベル level のプローブの間隔
        float normal_bias() const noexcept;                      // 読む位置を法線の向きにずらす長さ(一番細かい間隔の 1/4。面の裏のプローブを避ける)
        float fade_width() const noexcept;                       // 端で重みを 0 にしていく幅(レベル 0 の間隔の半分。一番短い辺の 1/4 を超えない)
        glm::vec3 brick_origin( u32 brick ) const noexcept;      // 葉のブリックの −x −y −z の角(ローカル)
        glm::vec3 probe_position( u32 brick, u32 probe ) const noexcept;   // プローブの位置(ローカル)
        std::optional<hit> find( glm::vec3 local ) const noexcept;         // 無ければ(ボリュームの外か値が無い)無し
    };

    // statics は静的な物の範囲(ワールドの軸に沿った箱)
    irradiance_volume_layout place_irradiance_volume( const irradiance_volume_shape& shape, std::span<const math::box> statics,
                                                      u32 max_bricks = asset::irradiance_volume_format::max_bricks );

    // SH と形式の値(half)の変換
    asset::irradiance_volume_format::probe pack_irradiance_probe( const shader::sh_l1::rgb& sh ) noexcept;
    shader::sh_l1::rgb unpack_irradiance_probe( const asset::irradiance_volume_format::probe& probe ) noexcept;

    // ベイクした値(.nirvol)
    struct irradiance_volume_data
    {
        guid id;
        u64 serial = next_serial();            // 値を見分ける番号(値を作るたびに変わる。読み直した値は同じ GUID でも別の番号)
        glm::mat4 world = glm::mat4( 1.0f );   // ベイクしたときのボリュームの配置(描くときもこの配置)
        irradiance_volume_layout layout;
        std::vector<asset::irradiance_volume_format::probe> probes;   // 葉のブリックの順に brick_probe_count 個ずつ

        // ローカルの位置 local の、ワールドの単位の法線 normal の照度 ÷ π(無ければ無し)
        std::optional<glm::vec3> sample( glm::vec3 local, glm::vec3 normal ) const noexcept;

        // 一覧(asset_manifest.txt)でのアセットの種類の名前(asset::file_assets が種類の確認に使う)
        static constexpr std::string_view asset_type = "irradiance_volume";
        static constexpr std::string_view label = "照度のボリューム";
        static result<irradiance_volume_data> load( std::vector<std::byte> file, const guid& asset_id );

        // 新しい serial(どのスレッドからでもよい)
        static u64 next_serial() noexcept;
    };

    using irradiance_volume_asset = asset::asset<irradiance_volume_data>;
    using irradiance_volume_assets = asset::file_assets<irradiance_volume_data>;

    // ファイルにする(エディタが保存に使う。GUID は data.id)
    std::vector<std::byte> write_irradiance_volume( const irradiance_volume_data& data );

    // 形 shape が、値 data をベイクしたときと同じか(配置・大きさ・レベル 0 の間隔・レベルの数を、place_irradiance_volume() と同じ
    // 決まりにそろえて比べる。静的な物の変化は見ない)。違えばベイクし直す
    bool irradiance_volume_matches( const irradiance_volume_shape& shape, const irradiance_volume_data& data ) noexcept;

    // アトラスの並び(葉のブリックの数から。1 つのブリックは shader::irradiance_atlas_brick_width × irradiance_atlas_brick_height)
    struct irradiance_atlas_layout
    {
        u32 row_bricks = 1;   // 1 行のブリックの数
        u32 width = 0;        // テクセル
        u32 height = 0;
    };

    irradiance_atlas_layout irradiance_atlas_layout_of( u32 bricks ) noexcept;

    // アトラスの 3 枚(t0・t1・t2。RGBA16F の half × 4、行の順)
    std::array<std::vector<u16>, 3> irradiance_atlas_texels( const irradiance_volume_data& data, const irradiance_atlas_layout& atlas );

    // GPU の参照の表(レベル 0 の参照の後にノードの参照)と、葉のブリック(uint4 × 数。xyz 位置、w レベル)
    std::vector<u32> irradiance_tree_of( const irradiance_volume_layout& layout );
    std::vector<u32> irradiance_bricks_of( const irradiance_volume_layout& layout );

    // view.parameters に入れる型(app::irradiance_volume_module がシーンの enabled な scene::irradiance_volume の data から作る)。
    // 先頭から shader::max_irradiance_volumes 個まで使い、読み込み中・失敗の値は飛ばす
    struct irradiance_volumes
    {
        std::vector<irradiance_volume_asset> volumes;
    };

    // ベイクするプローブ: 同じ位置のもの(ブリックの縁)を 1 つにまとめたワールドの位置と、ブリックのプローブ
    // (ブリック × brick_probe_count + 番号)から、まとめた番号への表
    struct irradiance_probe_set
    {
        std::vector<glm::vec3> positions;
        std::vector<u32> of_probe;
    };

    irradiance_probe_set irradiance_probe_set_of( const irradiance_volume_layout& layout, const glm::mat4& world );

    // ベイクした値(まとめた番号の順)から値を作る。back_ratio が inside_ratio を超えるプローブは物の中として使わず、ブリックの中の
    // 隣の使えるプローブの平均で埋める(埋まらなければ、使えるプローブ全体の平均)
    irradiance_volume_data finish_irradiance_volume( irradiance_volume_layout layout, const glm::mat4& world, const irradiance_probe_set& set,
                                                     std::span<const shader::sh_l1::rgb> sh, std::span<const float> back_ratio, float inside_ratio );
}
