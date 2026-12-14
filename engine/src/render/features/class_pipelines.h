#pragma once

// マテリアルの種類(両面・アルファで抜く)ごとに描き分けるパイプラインの組(src だけが読む)。
// 深度のプリパス・GBuffer・影が使う。パイプラインと、それが描く組の種類(indirect_draw_set)を一緒に持つ

#include "ne/render/indirect_renderer.h"
#include "ne/render/render_feature.h"

#include <array>
#include <span>
#include <string_view>

namespace ne::render::features
{
    // 組の種類のビット(indirect_draw_set::normal / fade に入れる)
    namespace class_bits
    {
        inline constexpr u8 of( u32 material_class ) noexcept { return indirect_draw_set::class_bit( material_class ); }
        inline constexpr u8 bits( u32 a, u32 b ) noexcept { return static_cast<u8>( of( a ) | of( b ) ); }

        inline constexpr u8 single_sided = bits( shader::material_class_opaque, shader::material_class_alpha_mask );
        inline constexpr u8 double_sided = bits( shader::material_class_double_sided, shader::material_class_alpha_mask_double_sided );
    }

    // パイプライン 1 つ: 描く組の種類、シェーダー、裏面を捨てるか(両面の組は捨てない)、デバッグ名
    struct class_pipeline_desc
    {
        indirect_draw_set set;
        const graphics_shaders* shaders = nullptr;
        rhi::cull_mode cull = rhi::cull_mode::back;
        std::string_view debug_name;
    };

    // 描くパスの execute に値で渡す(パイプラインのハンドルと組の種類)
    class class_draws
    {
    public:
        static constexpr std::size_t max_pipelines = 8;

        // 組のある種類だけ、パイプラインを設定して描く。frame(b1)は最初のパイプラインのときに 1 回だけ送る
        // (どのパイプラインも描画のものでルートシグネチャが同じなので、ルート引数は set_pipeline() をまたいで残る)
        template <class frame_type>
        void draw( rg_context& context, const indirect_renderer& indirect, const indirect_draw_list& list, const frame_type& frame ) const
        {
            draw_each( context, indirect, list, [ & ] { context.commands().set_constant_buffer( frame ); } );
        }

        // b1 を使わないシェーダー(ビューの値は b2 の ne_view から読む)
        void draw( rg_context& context, const indirect_renderer& indirect, const indirect_draw_list& list ) const
        {
            draw_each( context, indirect, list, [] {} );
        }

    private:
        friend class class_pipelines;

        // 組のある種類ごとにパイプラインを置いて描く。first は最初のパイプラインを置いた後に 1 回だけ呼ぶ
        template <class first_function>
        void draw_each( rg_context& context, const indirect_renderer& indirect, const indirect_draw_list& list, first_function&& first ) const
        {
            bool first_done = false;
            for( std::size_t i = 0; i < m_count; ++i )
            {
                if( list.has_groups( m_entries[ i ].set ) )
                {
                    context.commands().set_pipeline( m_entries[ i ].pipeline );
                    if( !first_done )
                    {
                        first();
                        first_done = true;
                    }
                    indirect.draw( context, list, m_entries[ i ].set );
                }
            }
        }

        struct entry
        {
            rhi::pipeline_handle pipeline;
            indirect_draw_set set;
        };
        std::array<entry, max_pipelines> m_entries = {};
        std::size_t m_count = 0;
    };

    class class_pipelines
    {
    public:
        // base(シェーダー・カリング・デバッグ名以外)と、パイプラインごとの desc から全部作る(1 つでも失敗すれば失敗)
        static result<class_pipelines> create( rhi::device& device, const rhi::graphics_pipeline_desc& base, std::span<const class_pipeline_desc> descs );

        bool empty() const noexcept { return m_count == 0; }
        class_draws draws() const noexcept;

    private:
        std::array<rhi::unique_pipeline, class_draws::max_pipelines> m_pipelines;
        std::array<indirect_draw_set, class_draws::max_pipelines> m_sets = {};
        std::size_t m_count = 0;
    };
}
