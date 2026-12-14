#pragma once

// 物理のモジュール(runtime_module.h)。ne_app に置き、ne_physics を PRIVATE でリンクする
// (physics は scene の上だけで動き、アプリを知らない。physics のヘッダーを使うゲームは ne_physics をリンクする)。
//
//     desc.modules.push_back( &ne::app::physics_module::type );
//     rt.module<app::physics_module>().world().raycast( … );   // 問い合わせ(physics/physics_world.h)
//     scene::update_third_person_cameras( registry, input, dt, rt.module<app::physics_module>().camera_obstruction() );
//
// - physics のコンポーネント(collider、rigid_body、character_controller)を runtime::components() に登録する
//   (エディタのメニューに出て、シーンのファイルに保存できる)
// - physics::context(メッシュコライダーは runtime のアセットとジョブで読む)と、runtime のシーンの physics_world を持ち、
//   simulation のステージで進める(エディタではプレイしている間だけ)
// - シーンより先に physics_world を壊す(release_scene())

#include "ne/app/runtime_module.h"
#include "ne/scene/camera.h"

#include <memory>

namespace ne::physics
{
    class context;
    class physics_world;
}

namespace ne::app
{
    class physics_module final : public runtime_module
    {
    public:
        static const module_type type;

        ~physics_module() override;

        physics::context& context() noexcept { return *m_context; }
        physics::physics_world& world() noexcept { return *m_world; }

        void release_scene() override;

        // 三人称のカメラが寄るための、物理の球のキャスト(scene::camera_obstruction。追うものの物体には当たらない。シーンが無ければ 1)
        scene::camera_obstruction camera_obstruction();

    private:
        static result<std::unique_ptr<runtime_module>> create( runtime& rt );   // type が使う
        physics_module( std::unique_ptr<physics::context> made_context, std::unique_ptr<physics::physics_world> made_world );

        std::unique_ptr<physics::context> m_context;
        std::unique_ptr<physics::physics_world> m_world;   // m_context より先に壊す
    };
}
