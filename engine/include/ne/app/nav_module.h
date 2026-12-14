#pragma once

// ナビゲーションのモジュール(runtime_module.h)。ne_app に置き、ne_nav を PRIVATE でリンクする
// (nav は scene の上だけで動き、アプリを知らない。nav のヘッダーを使うゲームは ne_nav をリンクする)。
//
//     desc.modules.push_back( &ne::app::nav_module::type );
//     if( const nav::nav_mesh* mesh = nav::baked_nav_mesh( registry ) ) { nav::nav_query query( *mesh ); … }
//
// - nav のコンポーネント(nav_mesh_settings、nav_modifier)と、NavMesh(.nnav)を読む関数を runtime::components() に登録する。
//   シーンを読むと nav_mesh_settings::baked の NavMesh を読み込む(読み終わるまで baked_nav_mesh() は nullptr)
// - nav::nav_world を持ち、game のステージ(ゲームの update() の後、物理の前)で、障害物(nav_obstacle)の穴を開け・戻し、
//   nav_agent をシーンの NavMesh の上で動かす(目的地は nav::set_destination()。止めている間は動かさない)。
//   障害物の穴を含む今の NavMesh は world().mesh()(焼いたものは nav::baked_nav_mesh())
// - 問い合わせ(nav_query)はゲームがスレッドごとに作る
// - シーンを空にしたら(runtime::clear_scene()。閉じる・切り替える・エディタの再生を止める)nav_world の状態を消す(clear_scene())。
//   読み込み中の NavMesh の数はアセットの置き場のもの(シーンに依らない)

#include "ne/app/runtime_module.h"

#include <memory>

namespace ne::nav
{
    class nav_world;
}

namespace ne::app
{
    class nav_module final : public runtime_module
    {
    public:
        static const module_type type;

        explicit nav_module( runtime& rt );
        ~nav_module() override;

        nav::nav_world& world() noexcept;

        void update_assets() override;
        u32 loading_count() const override;
        u64 asset_revision() const override;
        void clear_scene() override;

    private:
        struct impl;   // nav::nav_mesh_assets と nav::nav_world(nav のヘッダーを ne_app の外へ出さない)
        std::unique_ptr<impl> m_impl;
    };
}
