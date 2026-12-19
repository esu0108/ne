#pragma once

// 木などの植物のモジュール(runtime_module.h)。ne_app に置き、ne_terrain を PRIVATE でリンクする
// (植物のヘッダー ne/terrain/foliage.h を使うゲームは ne_terrain をリンクし、描画の機能を terrain::register_features() で登録する)。
//
//     desc.modules.push_back( &ne::app::foliage_module::type );
//     auto& foliage = rt.module<ne::app::foliage_module>();
//     foliage.set_kinds( { { .lods = { { .mesh = rt.meshes().load( cedar ) } }, .max_distance = 3000.0f } } );
//     foliage.set().assign( std::move( instances ), std::move( chunk_starts ) );
//     foliage.set().modify_chunk( chunk, []( std::span<ne::terrain::foliage_instance> trees ) { trees[ 0 ].scale = 0.0f; } );
//
// - ゲームスレッドで set() を書き換える。extract() で変わった塊を集め、描画スレッドへ渡す(描画しないフレームがあっても失わない)
// - 描画スレッド(prepare_view): 変更を terrain::gpu_foliage に入れる。種類の LOD のメッシュが全部読み終わったら、マテリアルの無い LOD は
//   メッシュの既定のマテリアルを読む。ビューの parameters に terrain::foliage_view を入れる(種類か読み込みの具合が変われば kinds_revision を進める)
// - シーンを空にしたら(runtime::clear_scene())植物も消す。植物はシーンのファイルに入らない(ゲームが作る)

#include "ne/app/runtime_module.h"

#include <memory>
#include <vector>

namespace ne::terrain
{
    class foliage_set;
    struct foliage_kind;
    struct foliage_look;
}

namespace ne::app
{
    class foliage_module final : public runtime_module
    {
    public:
        static const module_type type;

        explicit foliage_module( runtime& rt );
        ~foliage_module() override;

        terrain::foliage_set& set() noexcept;     // 全部の植物(ゲームスレッド)
        terrain::foliage_look& look() noexcept;   // 全体の見た目(ゲームスレッド。次のフレームから)
        // 種類(foliage_instance::kind の番号の順。ゲームスレッド。次のフレームから)
        void set_kinds( std::vector<terrain::foliage_kind> kinds );

        void extract( const module_extract_context& context ) override;
        void prepare_view( u32 packet_index, render::render_view& view ) override;
        u32 loading_count() const override;
        u64 asset_revision() const override;
        void clear_scene() override;
        void release_scene() override;

    private:
        struct impl;
        std::unique_ptr<impl> m_impl;
    };
}
