// ジョイントアタッチメント(anim::joint_attachment)と place_joint_attachments()

#include "ne/anim/joint_attachments.h"

#include "anim/component_registration.h"
#include "ne/anim/components.h"
#include "ne/core/log.h"
#include "ne/scene/component_registry.h"
#include "ne/scene/hierarchy.h"

#include <entt/entity/registry.hpp>

namespace ne::anim
{
    namespace
    {
        // ジョイントの名前から求めた番号(スケルトンと名前が変わったら求め直す。保存しない)
        struct joint_attachment_state
        {
            guid skeleton_id;
            std::string joint;
            i32 index = -1;
        };
    }

    void place_joint_attachments( entt::registry& registry )
    {
        // 走査中の実体からは外してよい(EnTT の view は後ろから回る)
        for( const entt::entity e : registry.view<joint_attachment_state>( entt::exclude<joint_attachment> ) )
        {
            registry.remove<joint_attachment_state>( e );
        }

        for( const auto [ e, attachment, current ] : registry.view<const joint_attachment, const scene::transform>().each() )
        {
            const entt::entity parent = scene::parent_of( registry, e );
            const animator* a = parent != entt::null ? registry.try_get<animator>( parent ) : nullptr;
            const pose* p = a ? registry.try_get<pose>( parent ) : nullptr;
            const skeleton* skel = a ? a->skeleton.get() : nullptr;
            if( p == nullptr || skel == nullptr || p->model().size() != skel->joint_count() )
            {
                continue;   // 親が animator を持たないか、スケルトンを読み込み中
            }
            joint_attachment_state& state = registry.get_or_emplace<joint_attachment_state>( e );
            if( state.skeleton_id != skel->id || state.joint != attachment.joint )
            {
                state = joint_attachment_state{ .skeleton_id = skel->id, .joint = attachment.joint, .index = skel->find_joint( attachment.joint ) };
                if( state.index < 0 )
                {
                    log_warning( "ジョイントアタッチメント(実体 {}): ジョイント {} が親(実体 {})のスケルトン {} にありません", entt::to_integral( e ), attachment.joint,
                                 entt::to_integral( parent ), skel->id.to_string() );
                }
            }
            if( state.index < 0 )
            {
                continue;
            }
            const scene::transform local = scene::decompose( p->model()[ static_cast<std::size_t>( state.index ) ] * attachment.offset.matrix() );
            if( local != current )
            {
                registry.patch<scene::transform>( e, [ &local ]( scene::transform& t ) { t = local; } );
            }
        }
    }

    void detail::register_joint_attachment_components( scene::component_registry& components )
    {
        components.component<joint_attachment>( "joint_attachment" )
            .field<&joint_attachment::joint>( "joint" )
            .field<&joint_attachment::offset>( "offset" );
    }
}
