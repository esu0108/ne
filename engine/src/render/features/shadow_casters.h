#pragma once

// 影を落とす物を深度だけ描くパイプライン(src だけが読む)。平行光源・点光源とスポットライト・ライトプローブのベイクの影が共有する。
// マテリアルの種類ごとに 1 つ: 不透明の物は頂点シェーダーだけ(ne.shadow.vs)、アルファで抜く物は ne.shadow_mask.vs / .ps で抜く。
// 両面の物は裏面も描く(片面の物は裏面を捨てる)

#include "render/features/class_pipelines.h"

namespace ne::render::features
{
    class shadow_casters
    {
    public:
        static result<shadow_casters> load( const feature_context& context );

        // desc(深度の形式・バイアス・クリップなど。シェーダー・カリング以外。デバッグ名は先頭に付く)でパイプラインを作り直す
        result<void> create( rhi::device& device, const rhi::graphics_pipeline_desc& desc );
        bool created() const noexcept { return !m_pipelines.empty(); }   // create() が全部作れた

        class_draws draws() const noexcept { return m_pipelines.draws(); }

    private:
        graphics_shaders m_opaque;   // 頂点シェーダーだけ
        graphics_shaders m_mask;     // 頂点シェーダー(UV も渡す)とアルファで抜くピクセルシェーダー
        class_pipelines m_pipelines;
    };
}
