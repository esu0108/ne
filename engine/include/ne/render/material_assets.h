#pragma once

// マテリアルのアセット(.nmat。ne/asset/material_file.h)。mesh_renderer::materials がメッシュのマテリアルのスロットごとに指す。
//
// - GUID で要求すると loading の asset<gpu_material> を返し、ワーカーで文字を読み、update() でテクスチャを要求して、
//   全部読み終わってから(失敗したものは無しとして)ready にする
// - reload()(asset_loader): 変換し直したもの(エディタでマテリアルを保存した)を読み直す。終わるまで前の値のまま。
//   値を読むのは所有スレッド(描画スレッド。gpu_scene)だけ。gpu_scene は content_hash の変化で描画の表を書き直す
// - テクスチャだけが読み直されて番号が変わったときは、sync_textures() が入れ直す
//
// スレッド: load() / reload() はどのスレッドからでもよい。update() は描画スレッド(テクスチャのバインドレス番号を使う)。

#include "ne/asset/asset.h"
#include "ne/asset/asset_database.h"
#include "ne/asset/asset_loader.h"
#include "ne/asset/material_format.h"
#include "ne/job/job.h"
#include "ne/render/gpu_texture.h"

#include "ne/interop/material.h"

#include <span>
#include <string_view>
#include <vector>

namespace ne::render
{
    // マテリアルが参照するテクスチャの GUID → バインドレス番号(見つからない・失敗したものは無し)
    struct texture_binding
    {
        guid id;
        u32 bindless = rhi::invalid_bindless_index;
    };

    // マテリアルのテクスチャの GUID を集める(重複なし)
    std::vector<guid> material_textures( const asset::material_format::material& material );
    // マテリアルの GPU の形(テクスチャの GUID をバインドレス番号に。見つからないものは無し)
    shader::material gpu_material_of( const asset::material_format::material& material, std::span<const texture_binding> textures ) noexcept;
    // マテリアルの描き方 → 描画グループのフラグ(shader::draw_group_flag_double_sided / alpha_mask)
    u32 material_group_flags( const asset::material_format::material& material ) noexcept;
    // マテリアルの無いスロット(空でメッシュの既定も無い・読み込みに失敗した)を描くマテリアル: 明るい灰色・金属でない・粗さ 0.5(片面・不透明)
    shader::material default_gpu_material() noexcept;

    struct gpu_material
    {
        static constexpr std::string_view asset_type = "material";   // インスペクタがアセットのフィールドに入れられるものを選ぶ

        guid id;
        asset::material_format::material source = {};   // ファイルの値(テクスチャは GUID で指す)
        shader::material gpu = {};                  // GPU の形(テクスチャはバインドレス番号で指す)
        u32 group_flags = 0;                        // 描画グループのフラグのうち、マテリアルから決まるもの(両面・切り抜き)
        std::vector<texture_asset> textures;        // 使うテクスチャ(マテリアルが生きている間は持っておく)
        u64 content_hash = 0;                       // 値とテクスチャの中身のハッシュ(読み直すと変わる)
        u32 texture_changes = 0;                    // 読んだ後にテクスチャの番号を入れ直した回数(sync_textures()。content_hash は変わらない)
    };

    using material_asset = asset::asset<gpu_material>;

    struct staged_material
    {
        guid id;
        asset::material_format::material value = {};
        std::vector<texture_asset> textures;
        bool textures_requested = false;
    };

    class material_assets final : public asset::asset_loader<gpu_material, staged_material>
    {
    public:
        material_assets( const asset::asset_database& database, job::scheduler& jobs, texture_assets& textures );
        ~material_assets();

        // テクスチャを読み直して番号が変わっていれば、使っているマテリアルに入れる(revision() も進む)。textures.update() の後、
        // 描く前に呼ぶ(前の番号のテクスチャは、もう捨ててある)。update() と同じスレッドから
        void sync_textures();

    private:
        result<staged_material> stage( std::vector<std::byte>&& file, const guid& asset_id ) override;
        result<std::optional<gpu_material>> finish( staged_material& staged, std::string_view source ) override;

        texture_assets& m_textures;
        u64 m_textures_revision = 0;   // sync_textures() で見た texture_assets::revision()
    };
}
