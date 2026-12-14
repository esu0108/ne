#pragma once

// アニメーションのモジュール(runtime_module.h)。ne_app に置き、ne_anim を PRIVATE でリンクする
// (anim は scene の上だけで動き、アプリを知らない。anim のヘッダーを使うゲームは ne_anim をリンクする)。
//
//     desc.modules.push_back( &ne::app::animation_module::type );
//     app::animation_module& motion = rt.module<app::animation_module>();
//     registry.emplace<anim::animator>( hero, anim::animator{ .skeleton = motion.skeletons().load( rig ) } );
//     const anim::animation_statistics& s = motion.world().statistics();
//
// - anim のコンポーネント(animator、揺れもの、ジョイントアタッチメントなど)と、スケルトン(.nskel)・クリップ(.nanim)を読む関数を runtime::components() に
//   登録する(シーンのファイルの animator が参照するスケルトンとクリップを読む)。置き場(anim::skeleton_assets・anim::clip_assets)を持ち、
//   描画スレッドの update_assets() で読み終えたものを最終処理する
// - シーンの anim::animation_world と anim::spring_bone_world を持ち、anim::register_systems() でステージに登録する
//   (animation のステージでポーズを作り、secondary_animation のステージで揺れものを揺らしてジョイントアタッチメントをジョイントに合わせる)
// - スキンの行列とブレンドシェイプの重み(anim::pose、scene::morph_weights)を、描画へ渡す差分に加える(anim::extract_deformations())。
//   スキンのあるメッシュやブレンドシェイプを変形して描くには、このモジュールが要る。
// - シーンより先に world を壊す(release_scene()。揺れものの world はシーンのシグナルにつないでいる)

#include "ne/app/runtime_module.h"

#include <memory>

namespace ne::asset
{
    template <class T>
    class file_assets;
}

namespace ne::anim
{
    class animation_world;
    class spring_bone_world;
    struct skeleton;
    struct clip;
}

namespace ne::app
{
    class animation_module final : public runtime_module
    {
    public:
        static const module_type type;

        explicit animation_module( runtime& rt );
        ~animation_module() override;

        asset::file_assets<anim::skeleton>& skeletons() noexcept;   // スケルトンのアセット(anim::skeleton_assets と同じ)
        asset::file_assets<anim::clip>& clips() noexcept;           // アニメーションのクリップのアセット(anim::clip_assets と同じ)
        anim::animation_world& world() noexcept;
        anim::spring_bone_world& springs() noexcept;

        void extract( const module_extract_context& context ) override;
        void update_assets() override;
        u32 loading_count() const override;
        u64 asset_revision() const override;
        void release_scene() override;

    private:
        struct impl;   // スケルトンとクリップの置き場・animation_world・spring_bone_world(anim のヘッダーを ne_app の外へ出さない)
        std::unique_ptr<impl> m_impl;
    };
}
