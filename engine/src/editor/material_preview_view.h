#pragma once

// マテリアルのタブの確認の球(ne.material_preview)。編集中の値をそのまま描く(保存・変換は要らない)。
//
//   material_preview_view preview( targets, textures );   // 描く先は置き場から借り、壊すときに返す
//   preview.set_material( value );               // 直したら
//   preview.orbit( drag_pixels );                // 左ドラッグで球の周りを回る、zoom() でホイール
//   preview.submit( frame, size );               // 毎フレーム(ゲームスレッド。ほかのテクスチャに描くビューの後)。隠れていれば大きさ 0
//   doc.set_image( node, { .texture = preview.image(), … } );
//
// - テクスチャは texture_assets に頼み、読めたものから使う(読み込み中・失敗は無しとして描き、読めたら描き直す)。使わなくなったものは手放す
// - 描くのは見た目が変わったときだけ(マテリアルの GPU の形・カメラ・描く先のテクスチャ)。止まっている間は GPU を使わない。
//   描く先を作り直した(大きさが変わった・隠れてから出た・使い回した)ら、中身が無いので必ず描く。シーンの変化では描き直さない
// - カメラは原点の球を見る(yaw・pitch・距離)。光はカメラから見て左上の手前から(回しても明るい側が見える)

#include "ne/app/application.h"
#include "ne/app/view_target.h"
#include "ne/asset/material_format.h"
#include "ne/render/gpu_texture.h"
#include "ne/render/material_preview.h"

#include "view_target_pool.h"

#include <glm/glm.hpp>

#include <memory>
#include <unordered_map>

namespace ne::editor
{
    class material_preview_view final : non_copyable
    {
    public:
        material_preview_view( view_target_pool& targets, render::texture_assets& textures );
        ~material_preview_view();
        material_preview_view( material_preview_view&& ) = delete;
        material_preview_view& operator=( material_preview_view&& ) = delete;

        void set_material( const asset::material_format::material& value );
        void orbit( glm::vec2 pixels ) noexcept;   // ドラッグの量(物理ピクセル)
        void zoom( float notches ) noexcept;       // ホイール(奥へ回すと近づく。球がちょうど収まる距離より近づかない)

        // テクスチャに描くビューを足す(変わっていなければ changed = false)。size は物理ピクセル(0 を含めば描かず、描く先を捨てる)
        void submit( app::frame_context& frame, glm::uvec2 size );
        u32 image() const noexcept { return m_target.bindless(); }   // UI の画像(描く先が無ければ 0)
        bool has_image() const noexcept { return m_target.valid(); }

        // 調べる・テスト用
        render::material_preview parameters() const;   // 今の入力(読み込み中・失敗したテクスチャは無し)
        glm::mat4 view_matrix() const noexcept;
        float distance() const noexcept { return fit_distance() * m_zoom; }   // 球の中心から(半径 1)
        float fit_distance() const noexcept;   // 今の縦横比で、球が余白を付けて収まる距離

    private:
        u64 ready_signature() const noexcept;   // 読めたテクスチャ(と bindless の番号)のマーク。読み終えると変わる

        view_target_pool& m_targets;
        render::texture_assets& m_textures;
        app::view_target& m_target;
        asset::material_format::material m_value = {};
        std::unordered_map<guid, render::texture_asset> m_loaded;   // 値が使うテクスチャ
        float m_yaw = 0.6f;        // ラジアン(Y 軸まわり。0 で +Z から見る)
        float m_pitch = 0.35f;     // ラジアン(正で上から見る)
        float m_zoom = 1.0f;       // fit_distance() に掛ける
        float m_aspect = 1.0f;     // 描く先の横 / 縦(submit() で替わる)
        bool m_camera_moved = true;
        bool m_value_changed = true;   // set_material() の後、まだ渡していない
        // 最後に渡した parameters()(値・カメラ・読めたテクスチャが変わったときだけ作り直す)
        std::shared_ptr<const render::material_preview> m_shared;
        u64 m_shared_ready = 0;   // そのときの ready_signature()
        // 最後に描いたもの(同じなら描かない)
        shader::material m_drawn = {};
        u32 m_drawn_flags = 0;
        rhi::texture_handle m_drawn_texture;   // 描いた描く先(作り直したら変わる)
    };
}
