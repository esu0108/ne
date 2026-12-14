#pragma once

// メッシュのタブの 3D の確認(ne.mesh_preview)。変換済みのメッシュ(mesh_assets)を描き、重ねる線(scene::debug_lines)を足す。
//
//   mesh_preview_view preview( targets, meshes );   // 描く先は置き場から借り、壊すときに返す
//   preview.set_mesh( id );  preview.frame( bounds );
//   preview.orbit( drag ); preview.pan( drag ); preview.zoom( wheel );
//   preview.set_mode( … ); set_lod(); set_selected_joint(); set_morph_weights(); set_lines();
//   preview.submit( frame, size );   // 毎フレーム(ほかのテクスチャに描くビューの後)。隠れていれば大きさ 0
//
// - 描くのは見た目が変わったときだけ(入力・カメラ・描く先・読み込んだメッシュが変わった)。止まっている間は GPU を使わない。
//   シーンの変化では描き直さない(offscreen_view::uses_scene = false)
// - カメラは注目点の周りを回る(yaw・pitch・距離)。frame() で境界球が収まる所へ。近くの面は距離に合わせる
// - 光はカメラから見て左上の手前から(回しても明るい側が見える)

#include "ne/app/application.h"
#include "ne/app/view_target.h"
#include "ne/asset/mesh_format.h"
#include "ne/render/mesh_assets.h"
#include "ne/render/mesh_preview.h"
#include "ne/scene/debug_draw.h"

#include "view_target_pool.h"

#include <glm/glm.hpp>

#include <memory>

#include <span>
#include <vector>

namespace ne::editor
{
    class mesh_preview_view final : non_copyable
    {
    public:
        mesh_preview_view( view_target_pool& targets, render::mesh_assets& meshes );
        ~mesh_preview_view();
        mesh_preview_view( mesh_preview_view&& ) = delete;
        mesh_preview_view& operator=( mesh_preview_view&& ) = delete;

        void set_mesh( guid id );   // 同じなら何もしない(変換し直したものは mesh_assets が入れ替える)
        void set_mode( render::mesh_preview_mode next ) noexcept;
        void set_lod( u32 level ) noexcept;
        void set_selected_joint( i32 joint ) noexcept;
        void set_morph_weights( std::span<const float> weights );
        void set_materials( std::span<const render::material_asset> materials );   // マテリアルのスロットの順(読み終えたら描き直す)
        void set_lines( scene::debug_lines lines );   // 重ねる線(同じなら描き直さない)

        // カメラ
        void orbit( glm::vec2 pixels ) noexcept;              // ドラッグの量(物理ピクセル)
        void pan( glm::vec2 pixels, float height ) noexcept;  // height は描く所の高さ(物理ピクセル)
        void zoom( float notches ) noexcept;                  // ホイール(奥へ回すと近づく)
        void frame( const asset::mesh_format::bounds& area ) noexcept;   // 全体を映す

        void submit( app::frame_context& context, glm::uvec2 size );
        u32 image() const noexcept { return m_target.bindless(); }
        bool has_image() const noexcept { return m_target.valid(); }

        // 調べる・テスト用
        render::mesh_preview parameters() const;
        glm::mat4 view_matrix() const noexcept;
        glm::vec3 target() const noexcept { return m_target_point; }
        float distance() const noexcept { return m_distance; }
        const render::mesh_asset& mesh() const noexcept { return m_mesh; }

    private:
        view_target_pool& m_targets;
        render::mesh_assets& m_meshes;
        app::view_target& m_target;
        guid m_id;
        render::mesh_asset m_mesh;
        render::mesh_preview_mode m_mode = render::mesh_preview_mode::material;
        u32 m_lod = 0;
        i32 m_joint = -1;
        std::vector<float> m_morph_weights;
        std::vector<render::material_asset> m_materials;
        std::shared_ptr<const scene::debug_lines> m_lines;   // 重ねる線(無ければ空。ビューと分け合い、変わったときだけ作る)
        std::shared_ptr<const render::mesh_preview> m_shared;   // 最後に渡した parameters()(m_changed のときだけ作り直す)
        glm::vec3 m_target_point = glm::vec3( 0.0f );
        float m_yaw = 0.6f;        // ラジアン(Y 軸まわり。0 で +Z から見る)
        float m_pitch = 0.3f;      // ラジアン(正で上から見る)
        float m_distance = 3.0f;
        float m_scale = 1.0f;      // メッシュの大きさ(境界球の半径。ズームの範囲と近くの面)
        bool m_changed = true;
        // 最後に描いたもの(同じなら描かない)
        const render::gpu_mesh* m_drawn_mesh = nullptr;
        u64 m_drawn_hash = 0;   // 変換し直して読み直したら・マテリアルを読み終えたら変わる
        rhi::texture_handle m_drawn_texture;
    };
}
