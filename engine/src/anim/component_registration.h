#pragma once

// anim の中だけの宣言: anim::register_components() が呼ぶ、型ごとの登録(実装は spring_bones.cpp / joint_attachments.cpp)

namespace ne::scene
{
    class component_registry;
}

namespace ne::anim::detail
{
    void register_spring_bone_components( scene::component_registry& components );
    void register_joint_attachment_components( scene::component_registry& components );
}
