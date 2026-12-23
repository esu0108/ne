#pragma once

// ライトマップ(静的な物の間接光。方向付き)。静的な物ごとにアトラスの領域(ne/render/lightmap_atlas.h)を割り当て、
// ページ(テクスチャ)のテクセルに、その面へ来る間接光を焼き込む:
//   色: 照度 ÷ π(RGB。太陽の直接光を除く。空・自己発光・太陽が他の面で跳ね返った光)
//   向き: 主な向き × 向きの偏り(長さ 0〜1)と、ベイクした法線の half Lambert(実行時に法線マップで光を偏らせる)
//
// ベイク(ne.lightmaps。after_opaque、ne.ddgi の後): view.parameters に lightmap_bake を入れている間、ページの順にベイクし、
// lightmap_bake_results(app::render_result::frame_outputs。render_feature::publish_frame())で進み具合と終わったページの値を返す。入れるのをやめる(か request を 0 にする)と止める。
// request を変えると初めからやり直す。1 ページは:
//   1. ラスター: 物の三角形をライトマップの UV でページに置き、テクセルがコピーする面の位置と法線を求める(縁にかかるだけのテクセルも)
//   2. トレース(DXR 1.1。スロット scene_tlas_complete があるフレームだけ。無ければ待つ): テクセルごとに samples 本の経路を、
//      1 フレームに samples_per_frame 本ずつたどる(パストレーシング。当たった面ごとに自己発光 + 太陽 × 影のレイを足し、
//      ディフューズで bounces の面まで跳ね返る。何にも当たらなければ空)
//   3. 平均 → ノイズ除去(À-trous を denoise_passes 回)→ 値の無いテクセルを dilation 回まわりから埋める → 色を BC6H にして読み戻す
// ページの後に、照度のボリューム(ne/render/irradiance_volume.h)のプローブを同じ光でベイクする(lightmap_bake::probes。
// max_probe_batch 個ずつ)。プローブの位置から全方向に probe_samples 本の経路をたどり、放射輝度を SH L1 に射影する。
// 最初に裏から当たった経路の割合も返す(物の中のプローブを見分ける)。
// 物のメッシュが読み込み中なら待つ。ライトマップの UV が無い・読めなかった物は飛ばす。
//
// 実行時: ベイクした結果は .nlmap(ne/asset/lightmap_format.h)。lightmap_assets で gpu_lightmap(ページごとの色 BC6H と向き BC7 の
// テクスチャ)にし、view.parameters の lightmap_view で渡す。ne.gbuffer は、割り当て(gpu_scene の instance_lightmaps。
// scene::lightmap_instance から)とライトマップの UV のある物で、ライトマップの間接光(ディフューズ)を求めて scene_color に足し、
// GBuffer に ne_gbuffer_flag_lightmap を立てる。ne.lighting はその画素の環境光のディフューズを足さない(スペキュラは足す)。
// 実行時の照度 ÷ π = 色 × ( 0.5 × n·d + 0.5 ) ÷ w(d = 向き.xyz × 2 − 1、w = 向き.w。n は法線マップ込みの法線)

#include "ne/asset/asset.h"
#include "ne/asset/asset_database.h"
#include "ne/asset/asset_loader.h"
#include "ne/asset/lightmap_file.h"
#include "ne/core/types.h"
#include "ne/interop/sh.h"
#include "ne/job/job.h"
#include "ne/rhi/device.h"

#include <glm/glm.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ne::render
{
    struct gpu_mesh;

    // ベイクする物(ページの中の領域)
    struct lightmap_bake_target
    {
        asset::asset<gpu_mesh> mesh;
        glm::mat4 world = glm::mat4( 1.0f );
        u32 page = 0;
        glm::vec4 scale_offset = glm::vec4( 1.0f, 1.0f, 0.0f, 0.0f );   // ライトマップの UV → ページの UV の変換(xy が倍率、zw がずれ)
    };

    // ベイクの要求(view.parameters に入れる。request が 0 なら無し)
    struct lightmap_bake
    {
        u64 request = 0;
        u32 page_resolution = 1024;   // ページの一辺(テクセル)
        u32 page_count = 0;
        std::vector<lightmap_bake_target> targets;
        std::vector<glm::vec3> probes;   // 照度のボリュームのプローブ(ワールドの位置)
    };

    inline constexpr u32 max_probe_batch = 1u << 18;   // 1 回にベイクするプローブの数

    // ベイクのしかた(ne.lightmaps のパラメータ)
    struct lightmap_bake_settings
    {
        u32 samples = 512;             // テクセルごとにたどる経路の数
        u32 samples_per_frame = 4;     // 1 フレームにたどる経路の数(テクセルごと)
        u32 bounces = 4;               // 経路で光を集める面の数の上限(3 つ目からはロシアンルーレットで打ち切る)
        u32 denoise_passes = 4;        // ノイズ除去(À-trous)の回数(間隔 1, 2, 4, …)
        u32 dilation = 4;              // 値の無いテクセルを埋める回数(チャートの外へ広げるテクセル数)
        float inside_ratio = 0.25f;    // 裏から当たったレイの割合がこれを超えるテクセルは物の中(値なし。周りから埋める)
        u32 probe_samples = 1024;      // プローブごとにたどる経路の数
        u32 probe_samples_per_frame = 16;
    };

    // 1 ページの値(テクセルの行の順)
    struct lightmap_page_values
    {
        u32 page = 0;
        u32 resolution = 0;
        std::vector<std::byte> color;       // BC6H(符号なし。4×4 のブロックの行の順。照度 ÷ π)
        std::vector<std::byte> direction;   // RGBA8(xyz 向き × 0.5 + 0.5、w ベイクした法線の half Lambert)
    };

    // プローブのまとまりの値(lightmap_bake::probes の first から順に)
    struct irradiance_probe_values
    {
        u32 first = 0;
        std::vector<shader::sh_l1::rgb> sh;   // 放射輝度の SH L1
        std::vector<float> back_ratio;        // 最初に裏から当たった経路の割合(大きければ物の中)
    };

    enum class lightmap_bake_state : u8
    {
        waiting,    // 物のメッシュの読み込みか、加速構造(scene_tlas_complete)を待っている
        baking,
        finished,   // 終わった(最後のページを返した)
        failed,     // 続けられない(内容は error)
    };

    struct lightmap_bake_result
    {
        u64 request = 0;
        lightmap_bake_state state = lightmap_bake_state::baking;
        u32 page = 0;          // ベイクしているページの番号
        u32 page_count = 0;
        float progress = 0.0f; // 全体の進み具合(0〜1)
        std::optional<lightmap_page_values> values;   // このフレームに終わったページの値(無ければ無し)
        std::optional<irradiance_probe_values> probes;   // このフレームに終わったプローブのまとまりの値(無ければ無し)
        std::string error;
    };

    // frame_outputs に出る型(ベイクしている間、フレームごとに 1 つ)
    struct lightmap_bake_results
    {
        std::vector<lightmap_bake_result> results;
    };

    // GPU に送ったライトマップ
    struct gpu_lightmap
    {
        static constexpr std::string_view asset_type = "lightmaps";   // インスペクタがアセットのフィールドに入れられるものを選ぶ

        guid id;
        u32 page_count = 0;
        u32 resolution = 0;
        std::vector<rhi::texture_handle> textures;   // ページのテクスチャ(ページごとに、色(BC6H)・向き(BC7)の順)
        rhi::buffer_handle pages;                    // uint2 × page_count(色と向きのバインドレス番号。ne.gbuffer が読む)
        u32 pages_bindless = rhi::invalid_bindless_index;
    };

    using lightmap_asset = asset::asset<gpu_lightmap>;

    result<gpu_lightmap> create_gpu_lightmap( rhi::device& device, const asset::lightmap_file_view& file, std::string_view debug_name );
    void destroy_gpu_lightmap( rhi::device& device, gpu_lightmap& lightmap );

    // ライトマップのアセット(種類 "lightmaps"。変換後の向きが BC7 のもの)。検証はワーカー、GPU への転送は update()
    class lightmap_assets final : public asset::asset_loader<gpu_lightmap, std::vector<std::byte>>
    {
    public:
        lightmap_assets( rhi::device& device, const asset::asset_database& database, job::scheduler& jobs );
        ~lightmap_assets();

    private:
        result<std::vector<std::byte>> stage( std::vector<std::byte>&& file, const guid& asset_id ) override;
        result<std::optional<gpu_lightmap>> finish( std::vector<std::byte>& file, std::string_view source ) override;
        void destroy( gpu_lightmap& lightmap ) override;
        u64 staged_bytes( const std::vector<std::byte>& file ) const override;

        rhi::device& m_device;
    };

    // view.parameters に入れるライトマップ(app::lightmap_module が scene::lightmaps から入れる)。読み込み中なら使わない
    struct lightmap_view
    {
        lightmap_asset lightmap;
    };
}
