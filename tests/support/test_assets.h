#pragma once

// テスト用のアセット。変換済みの形式(.nmesh / .ntex)を、変換ツールを使わずに小さく作る。

#include "ne/core/guid.h"
#include "support/temp_folder.h"

#include <glm/glm.hpp>

#include <cstddef>
#include <filesystem>
#include <initializer_list>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ne::test
{
    // 三角形を submesh_count 個持つメッシュ(名前の無いマテリアルのスロット 1 つ)
    std::vector<std::byte> make_mesh_file( const guid& id, u32 submesh_count = 1, u32 lod_count = 1 );
    // 三角形 3 つ(サブメッシュ 3 つ)とマテリアルのスロット 3 つ: opaque、masked、double_sided。
    // 割り当てるマテリアルの例は masked_material / double_sided_material。defaults はスロットの既定のマテリアル(足りない分は無し)
    std::vector<std::byte> make_material_mesh_file( const guid& id, std::span<const guid> defaults = {} );
    inline constexpr std::string_view masked_material = "alpha = mask\nalpha_cutoff = 0.3\ndouble_sided = true\n";   // 両面でアルファで抜く
    inline constexpr std::string_view double_sided_material = "double_sided = true\n";

    // スキンのある三角形 1 つ(頂点 v はジョイント v % joint_count に付く。ジョイントごとの境界は頂点の位置で半径 0.1)
    std::vector<std::byte> make_skinned_mesh_file( const guid& id, const guid& skeleton, u32 joint_count );
    std::vector<std::byte> make_morph_mesh_file( const guid& id, const guid& skeleton, u32 joint_count );

    // スケルトンのジョイント(回転と拡大の無い、移動だけの初期のポーズ)
    struct test_joint
    {
        std::string name;
        i32 parent = -1;                           // -1 はルート。自分より前の番号
        glm::vec3 translation = glm::vec3( 0.0f );   // 親から見た位置
    };
    // スケルトン(.nskel)。スキンのジョイントは全部(並びも同じ)、バインドポーズの逆行列は初期のポーズのモデル空間の位置から求める
    std::vector<std::byte> make_skeleton_file( const guid& id, std::span<const test_joint> joints );

    // y = height の水平な正方形(三角形2つ。表が +Y)。物理のメッシュコライダーのテストに使う。
    // lightmap_uvs ならライトマップの UV(正方形を [0, 1] に。解像度 64)を持つ
    std::vector<std::byte> make_floor_mesh_file( const guid& id, float half_size, float height = 0.0f, bool lightmap_uvs = false );

    // 16bit PCM の音(のこぎり波)。frame_count × channels 個のサンプル。loop_end が 0 ならループの終わりは最後
    std::vector<std::byte> make_sound_file( const guid& id, u32 sample_rate = 48000, u32 channels = 1, u64 frame_count = 4800, u64 loop_start = 0,
                                            u64 loop_end = 0 );
    // ストリーミングの音(ogg は Ogg Vorbis のストリーム)
    std::vector<std::byte> make_vorbis_sound_file( const guid& id, std::span<const std::byte> ogg, u32 sample_rate, u32 channels, u64 frame_count,
                                                   u64 loop_start = 0, u64 loop_end = 0 );

    // ライトマップ(.nlmap)。色のブロックはページの番号、向きは RGBA8(元ファイル)か BC7(変換後)のバイト 0x80
    std::vector<std::byte> make_lightmap_file( const guid& id, u32 page_count, u32 resolution, bool cooked = true );

    // BC7 sRGB の size × size のテクスチャ(size は 4 以上の 2 の累乗。mip は 4x4 まで。既定は 4x4 の 1 つだけ)
    std::vector<std::byte> make_texture_file( const guid& id, u32 size = 4 );

    // アセットのフォルダ(ファイルとマニフェスト asset_manifest.txt)を作る
    class asset_folder final
    {
    public:
        void add( const guid& id, std::string_view type, std::string_view file_name, std::span<const std::byte> data );
        // lod_count > 1 なら LOD を複数持つ(LOD l の誤差は 0.1 × l、範囲は同じ三角形を LOD ごとにコピーしたもの)
        void add_mesh( const guid& id, u32 submesh_count = 1, u32 lod_count = 1 );
        void add_material( const guid& id, std::string_view text );   // .nmat(ne/asset/material_file.h の形式)
        void add_floor_mesh( const guid& id, float half_size, float height = 0.0f, bool lightmap_uvs = false );
        void add_material_mesh( const guid& id, std::span<const guid> defaults = {} );   // make_material_mesh_file()
        void add_skinned_mesh( const guid& id, const guid& skeleton, u32 joint_count );
        // 三角形とブレンドシェイプ 2 つ(open: 頂点 2 を +Y へ 2、既定 0 / wide: 頂点 1 を +X へ 1、既定 0.5)。skeleton があればスキンも
        void add_morph_mesh( const guid& id, const guid& skeleton = {}, u32 joint_count = 0 );
        void add_texture( const guid& id, u32 size = 4 );
        // 環境(.nibl): BC6H のキューブマップ 8²・mip 4、BRDF の表 4²、SH は i 番目の係数が ( i + 1 ) × ( 1, 2, 3 ) / 10
        void add_environment( const guid& id );
        void add_lightmap( const guid& id, u32 page_count = 2, u32 resolution = 8 );   // make_lightmap_file()(変換後)
        void add_sound( const guid& id, u32 sample_rate = 48000, u32 channels = 1, u64 frame_count = 4800 );
        void add_broken( const guid& id, std::string_view type );   // 読めないファイル

        // マニフェストを書く(add の後で呼ぶ)
        void finish() const;
        const std::filesystem::path& path() const noexcept { return m_folder.path(); }

    private:
        temp_folder m_folder;
        std::string m_manifest;
    };

    // 本物の <実行ファイルのフォルダ>/shaders の代わり: 中身のないシェーダー(<name>.cso。偽の rhi は中身を見ない)と、
    // ビルドがいつもそこに置くエンジンの共通のデータ(ne_data の BRDF の表。大きさだけ合わせて中身は 0)。
    // 共通のデータが無いときのテストは、path() から消して確認する
    class shader_folder final
    {
    public:
        explicit shader_folder( std::initializer_list<std::string_view> names );
        const std::filesystem::path& path() const noexcept { return m_folder.path(); }

    private:
        temp_folder m_folder;
    };
}
