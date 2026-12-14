// FBX のスケルトンとアニメーション

#include "fbx_animation.h"

#include "fbx_util.h"
#include "model_import_util.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <iterator>
#include <string_view>
#include <string>

namespace ne::cook::fbx
{
    namespace
    {
        using property = asset::animation_format::property;

        // 全フレームの値のどれかが初期の値と違うか(回転は四元数の向きを問わない)
        bool moves( property target, const std::vector<float>& values, const float* rest )
        {
            const u32 components = asset::animation_format::component_count( target );
            for( std::size_t f = 0; f < values.size(); f += components )
            {
                const float* v = values.data() + f;
                if( target == property::rotation )
                {
                    const float dot = v[ 0 ] * rest[ 0 ] + v[ 1 ] * rest[ 1 ] + v[ 2 ] * rest[ 2 ] + v[ 3 ] * rest[ 3 ];
                    if( 1.0f - std::abs( dot ) > 1e-6f )
                    {
                        return true;
                    }
                    continue;
                }
                for( u32 c = 0; c < components; ++c )
                {
                    if( std::abs( v[ c ] - rest[ c ] ) > 1e-5f )
                    {
                        return true;
                    }
                }
            }
            return false;
        }

        class animation_importer
        {
        public:
            animation_importer( const ufbx_scene& fbx_scene, const skeleton_data* skeleton, const std::vector<i32>& node_to_joint,
                                std::span<const morph_channel> morphs, float rate )
                : m_scene( fbx_scene ), m_skeleton( skeleton ), m_morphs( morphs ), m_rate( rate )
            {
                if( m_skeleton )
                {
                    m_joint_nodes.assign( m_skeleton->joints.size(), nullptr );
                    for( std::size_t n = 0; n < node_to_joint.size(); ++n )
                    {
                        if( node_to_joint[ n ] >= 0 )
                        {
                            m_joint_nodes[ static_cast<std::size_t>( node_to_joint[ n ] ) ] = m_scene.nodes.data[ n ];
                        }
                    }
                }
            }

            std::vector<animation_data> run()
            {
                std::vector<animation_data> animations;
                for( std::size_t s = 0; s < m_scene.anim_stacks.count; ++s )
                {
                    animation_data out = import_stack( *m_scene.anim_stacks.data[ s ], s );
                    if( !out.channels.empty() )
                    {
                        animations.push_back( std::move( out ) );
                    }
                }
                return animations;
            }

        private:
            animation_data import_stack( const ufbx_anim_stack& stack, std::size_t index )
            {
                animation_data out;
                out.name = stack.name.length > 0 ? std::string( view( stack.name ) ) : std::format( "animation{}", index );
                out.duration = static_cast<float>( std::max( stack.time_end - stack.time_begin, 0.0 ) );
                out.frame_count = resampled_frame_count( out.duration, m_rate );
                m_times.resize( out.frame_count );
                for( u32 f = 0; f < out.frame_count; ++f )
                {
                    m_times[ f ] = stack.time_begin + static_cast<double>( frame_time( out.duration, out.frame_count, f ) );
                }
                for( std::size_t j = 0; j < m_joint_nodes.size(); ++j )
                {
                    add_joint( *stack.anim, static_cast<u16>( j ), out );
                }
                for( const morph_channel& morph : m_morphs )
                {
                    add_weight( *stack.anim, morph, out );
                }
                return out;
            }

            // ジョイントの移動・回転・拡大(初期のポーズから変わるものだけ)
            void add_joint( const ufbx_anim& fbx_anim, u16 joint, animation_data& out ) const
            {
                std::vector<float> translation, rotation, scale;
                for( std::size_t f = 0; f < m_times.size(); ++f )
                {
                    const ufbx_transform tr = ufbx_evaluate_transform( &fbx_anim, m_joint_nodes[ joint ], m_times[ f ] );
                    const glm::vec3 t = to_glm( tr.translation );
                    const glm::quat q = to_glm( tr.rotation );
                    const glm::vec3 s = to_glm( tr.scale );
                    translation.insert( translation.end(), { t.x, t.y, t.z } );
                    rotation.insert( rotation.end(), { q.x, q.y, q.z, q.w } );
                    scale.insert( scale.end(), { s.x, s.y, s.z } );
                    if( f > 0 )
                    {
                        align_hemisphere( rotation.data() + ( f - 1 ) * 4, rotation.data() + f * 4 );
                    }
                }
                const skeleton_data::joint& rest = m_skeleton->joints[ joint ];
                const float rest_rotation[ 4 ] = { rest.rotation.x, rest.rotation.y, rest.rotation.z, rest.rotation.w };
                add_if_moves( out, joint, property::translation, std::move( translation ), &rest.translation.x );
                add_if_moves( out, joint, property::rotation, std::move( rotation ), rest_rotation );
                add_if_moves( out, joint, property::scale, std::move( scale ), &rest.scale.x );
            }

            // ブレンドシェイプの重み(既定の重みから変わるものだけ)
            void add_weight( const ufbx_anim& fbx_anim, const morph_channel& morph, animation_data& out ) const
            {
                std::vector<float> values;
                values.reserve( m_times.size() );
                for( const double time : m_times )
                {
                    values.push_back( static_cast<float>( ufbx_evaluate_blend_weight( &fbx_anim, morph.channel, time ) ) );
                }
                add_if_moves( out, static_cast<u16>( morph.target ), property::morph_weight, std::move( values ), &morph.default_weight );
            }

            static void add_if_moves( animation_data& out, u16 joint, property target, std::vector<float>&& values, const float* rest )
            {
                if( moves( target, values, rest ) )
                {
                    out.channels.push_back( { joint, target, std::move( values ) } );
                }
            }

            const ufbx_scene& m_scene;
            const skeleton_data* m_skeleton;
            std::span<const morph_channel> m_morphs;
            float m_rate;
            std::vector<const ufbx_node*> m_joint_nodes;   // ジョイント → ufbx のノード
            std::vector<double> m_times;                    // 今のスタックのフレームごとの時刻
        };
    }

    bool has_skin( const ufbx_scene& fbx_scene ) noexcept
    {
        for( std::size_t i = 0; i < fbx_scene.skin_deformers.count; ++i )
        {
            const ufbx_skin_deformer& skin = *fbx_scene.skin_deformers.data[ i ];
            for( std::size_t c = 0; c < skin.clusters.count; ++c )
            {
                if( skin.clusters.data[ c ]->bone_node != nullptr )
                {
                    return true;
                }
            }
        }
        return false;
    }

    skeleton_data import_skeleton( const ufbx_scene& fbx_scene, std::vector<i32>& node_to_joint, skin_palette& palette )
    {
        skeleton_data skeleton;
        node_to_joint.assign( fbx_scene.nodes.count, -1 );
        palette.assign( fbx_scene.skin_deformers.count, {} );
        const auto add = [ & ]( auto& self, const ufbx_node* node ) -> i32 {
            if( node == nullptr || node->is_root )
            {
                return -1;
            }
            if( const i32 existing = node_to_joint[ node->typed_id ]; existing >= 0 )
            {
                return existing;
            }
            skeleton_data::joint j;
            j.parent = self( self, node->parent );   // 親を先に
            j.name = std::string( view( node->name ) );
            j.translation = to_glm( node->local_transform.translation );
            j.rotation = to_glm( node->local_transform.rotation );
            j.scale = to_glm( node->local_transform.scale );
            const i32 index = static_cast<i32>( skeleton.joints.size() );
            node_to_joint[ node->typed_id ] = index;
            skeleton.joints.push_back( std::move( j ) );
            return index;
        };
        // (ボーン, バインドの逆行列)の組 → スキンのジョイント。メッシュごとに空間が違えば逆行列も違うので別のジョイントにする
        const auto skin_joint = [ & ]( u32 joint, const glm::mat4& inverse_bind ) -> u32 {
            for( std::size_t k = 0; k < skeleton.skin_joints.size(); ++k )
            {
                if( skeleton.skin_joints[ k ] == joint && skeleton.inverse_bind[ k ] == inverse_bind )
                {
                    return static_cast<u32>( k );
                }
            }
            skeleton.skin_joints.push_back( joint );
            skeleton.inverse_bind.push_back( inverse_bind );
            return static_cast<u32>( skeleton.skin_joints.size() - 1 );
        };
        for( std::size_t i = 0; i < fbx_scene.skin_deformers.count; ++i )
        {
            const ufbx_skin_deformer& skin = *fbx_scene.skin_deformers.data[ i ];
            std::vector<u32>& clusters = palette[ skin.typed_id ];
            clusters.reserve( skin.clusters.count );
            for( std::size_t c = 0; c < skin.clusters.count; ++c )
            {
                const ufbx_skin_cluster& cluster = *skin.clusters.data[ c ];
                const u32 joint = static_cast<u32>( std::max( add( add, cluster.bone_node ), 0 ) );
                clusters.push_back( skin_joint( joint, to_glm( cluster.geometry_to_bone ) ) );   // メッシュの空間 → ボーンの空間(バインド時)
            }
        }
        return skeleton;
    }

    std::vector<animation_data> import_animations( const ufbx_scene& fbx_scene, const skeleton_data* skeleton, const std::vector<i32>& node_to_joint,
                                                   std::span<const morph_channel> morphs, float rate )
    {
        return animation_importer( fbx_scene, skeleton, node_to_joint, morphs, rate ).run();
    }

    u32 skipped_node_animations( const ufbx_scene& fbx_scene, const std::vector<i32>& node_to_joint )
    {
        constexpr std::string_view transforms[] = { "Lcl Translation", "Lcl Rotation", "Lcl Scaling" };
        u32 count = 0;
        for( std::size_t l = 0; l < fbx_scene.anim_layers.count; ++l )
        {
            const ufbx_anim_layer& layer = *fbx_scene.anim_layers.data[ l ];
            for( std::size_t p = 0; p < layer.anim_props.count; ++p )
            {
                const ufbx_anim_prop& prop = layer.anim_props.data[ p ];
                const ufbx_node* node = ufbx_as_node( prop.element );
                if( node == nullptr || std::ranges::find( transforms, view( prop.prop_name ) ) == std::end( transforms ) )
                {
                    continue;
                }
                const bool joint = node->typed_id < node_to_joint.size() && node_to_joint[ node->typed_id ] >= 0;
                count += joint ? 0u : 1u;
            }
        }
        return count;
    }
}
