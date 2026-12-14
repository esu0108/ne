#include "ne/app/animation_module.h"

#include "ne/anim/animation_world.h"
#include "ne/anim/clip.h"
#include "ne/anim/components.h"
#include "ne/anim/deformations.h"
#include "ne/anim/skeleton.h"
#include "ne/anim/spring_bones.h"
#include "ne/app/runtime.h"
#include "ne/scene/component_registry.h"

namespace ne::app
{
    namespace
    {
        result<std::unique_ptr<runtime_module>> create_animation_module( runtime& rt )
        {
            return std::unique_ptr<runtime_module>( std::make_unique<animation_module>( rt ) );
        }
    }

    const module_type animation_module::type{ "ne.animation", &create_animation_module };

    // 壊す順(並びの逆): world(シーンのシグナルにつないでいる)→ 置き場(animator が参照を持つ。シーンは runtime が先に消す)
    struct animation_module::impl
    {
        explicit impl( runtime& rt )
            : skeletons( rt.assets(), rt.jobs() ),
              clips( rt.assets(), rt.jobs() ),
              world( std::make_unique<anim::animation_world>( rt.scene(), rt.jobs() ) ),
              springs( std::make_unique<anim::spring_bone_world>( rt.scene(), rt.jobs() ) )
        {
        }

        anim::skeleton_assets skeletons;
        anim::clip_assets clips;
        std::unique_ptr<anim::animation_world> world;
        std::unique_ptr<anim::spring_bone_world> springs;
    };

    animation_module::animation_module( runtime& rt ) : m_impl( std::make_unique<impl>( rt ) )
    {
        anim::register_components( rt.components() );
        rt.components().types().asset_loader<anim::skeleton>( [ this ]( const guid& id ) { return m_impl->skeletons.load( id ); } );
        rt.components().types().asset_loader<anim::clip>( [ this ]( const guid& id ) { return m_impl->clips.load( id ); } );
        anim::register_systems( rt.schedule(), *m_impl->world, m_impl->springs.get() );
    }

    animation_module::~animation_module() = default;

    anim::skeleton_assets& animation_module::skeletons() noexcept { return m_impl->skeletons; }
    anim::clip_assets& animation_module::clips() noexcept { return m_impl->clips; }
    anim::animation_world& animation_module::world() noexcept { return *m_impl->world; }
    anim::spring_bone_world& animation_module::springs() noexcept { return *m_impl->springs; }

    void animation_module::extract( const module_extract_context& context )
    {
        anim::extract_deformations( context.registry, context.delta );
    }

    void animation_module::update_assets()
    {
        m_impl->skeletons.update();
        m_impl->clips.update();
    }

    u32 animation_module::loading_count() const { return m_impl->skeletons.loading_count() + m_impl->clips.loading_count(); }
    u64 animation_module::asset_revision() const { return m_impl->skeletons.revision() + m_impl->clips.revision(); }

    void animation_module::release_scene()
    {
        m_impl->springs.reset();
        m_impl->world.reset();
    }
}
