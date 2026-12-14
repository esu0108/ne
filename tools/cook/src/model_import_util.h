#pragma once

// 読み込み側(glTF・FBX)が共有する処理(src だけが読む): メッシュの置き方、法線・接線、スキンの重み、テクスチャの参照、
// アニメーションのサンプルの間隔、読み飛ばしたものの知らせ方

#include "mesh_data.h"
#include "model_data.h"

#include <glm/glm.hpp>

#include <filesystem>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace ne::cook
{
    // マテリアルの値の既定(白、粗さ 0.5)
    asset::material_format::material default_material();

    // マテリアルの無いプリミティブ・面のスロット(既定のマテリアル。最初に頼まれたときに足し、以後は同じ番号)
    u32 default_material_slot( mesh_data& mesh, std::optional<u32>& slot );

    // 同じマテリアルのサブメッシュ(ノード・プリミティブごと)を 1 つにまとめる(マテリアルを最初に使った順。三角形の順は保つ)
    void merge_parts_by_material( mesh_data& mesh );

    // サブメッシュが使うマテリアルのスロットだけを、最初に使った順に残す
    void keep_used_materials( mesh_data& mesh );

    // メッシュを置く変換(法線は逆転置、負のスケールなら三角形の向きを戻す)
    struct mesh_placement
    {
        glm::mat4 world;
        glm::mat3 linear = glm::mat3( world );
        glm::mat3 normal_matrix = glm::transpose( glm::inverse( linear ) );
        bool flip_winding = glm::determinant( linear ) < 0.0f;
    };

    // 法線が無い頂点の範囲用: 面積で重み付けした頂点法線
    void compute_normals( mesh_data& mesh, u32 first_vertex, u32 vertex_count, u32 first_index, u32 index_count );

    // 接線が無い頂点の範囲用: UV から求める(Lengyel の方法)。
    // UV が無い、または縮退している頂点は法線に垂直な任意の方向にする
    void compute_tangents( mesh_data& mesh, u32 first_vertex, u32 vertex_count, u32 first_index, u32 index_count );

    // ファイルにある接線を、法線に直交する単位ベクトルにする(法線の向きの成分を除く。ファイルの接線は直交していないことがある)。
    // 残りの長さが 0 なら (1, 0, 0)
    glm::vec3 orthogonal_tangent( const glm::vec3& tangent, const glm::vec3& normal );

    struct joint_weight
    {
        u32 joint = 0;
        float weight = 0.0f;
    };

    // スキンの頂点: 重みの大きい順に 4 つ、合計 65535 の unorm16 にする。範囲外のジョイントの重みは捨て、invalid に数える。
    // 重みが無ければ最初のジョイントに付ける
    asset::mesh_format::skin_vertex pack_skin( std::span<const joint_weight> influences, u32 joint_count, u32& invalid );

    // テクスチャの参照: 用途と画像の組ごとに1つ(同じ組は共有する)。どちらの画像も無ければ -1
    i32 texture_for( std::vector<model_materials::texture_ref>& textures, asset::texture_format::usage usage, i32 image_index, i32 occlusion_image = -1 );

    // アニメーションを等間隔(rate)にサンプルし直すときのフレームの数(最初と最後を含む。2 以上)
    u32 resampled_frame_count( float duration, float rate ) noexcept;

    // フレーム f の時刻(0 〜 duration)
    inline float frame_time( float duration, u32 frame_count, u32 f ) noexcept
    {
        return duration * static_cast<float>( f ) / static_cast<float>( frame_count - 1 );
    }

    // 回転(xyzw)を前のフレームと同じ半球にそろえる(再生時の nlerp が近い側を通るように)
    void align_hemisphere( const float* previous, float* q ) noexcept;

    // 読み込みの知らせ(glTF・FBX で同じ書き方。log_warning。count が 0 なら何もしない)。メッシュとアニメーションの読み込みだけが使う
    // (マテリアルの知らせは model_materials::material::warnings に入れ、取り込みが知らせる):
    //   warn_skipped: 「<ファイル>: <what>を <count> 個読み飛ばしました<note>」
    //   warn_found:   「<ファイル>: <what>が <count> 個あります<note>」(読んだが直したもの)
    void warn_skipped( const std::filesystem::path& path, u32 count, std::string_view what, std::string_view note = {} );
    void warn_found( const std::filesystem::path& path, u32 count, std::string_view what, std::string_view note = {} );
}
