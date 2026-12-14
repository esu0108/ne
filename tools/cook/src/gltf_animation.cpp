// glTF のスケルトンとアニメーション

#include "gltf_animation.h"

#include "model_import_util.h"

#include <fastgltf/glm_element_traits.hpp>
#include <fastgltf/tools.hpp>

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <format>
#include <span>

namespace ne::cook::gltf
{
    namespace
    {
        std::vector<i32> node_parents( const fastgltf::Asset& document )
        {
            std::vector<i32> parents( document.nodes.size(), -1 );
            for( std::size_t n = 0; n < document.nodes.size(); ++n )
            {
                for( const std::size_t child : document.nodes[ n ].children )
                {
                    if( child < parents.size() )
                    {
                        parents[ child ] = static_cast<i32>( n );
                    }
                }
            }
            return parents;
        }

        // glTF のサンプラー(キーフレーム)。values はキーごとに components 個(CUBICSPLINE は接線を含めて 3 倍)
        struct sampler_keys
        {
            std::span<const float> times;
            std::span<const float> values;
            u32 components = 1;
            fastgltf::AnimationInterpolation interpolation = fastgltf::AnimationInterpolation::Linear;
            bool rotation = false;   // 四元数(xyzw)。球面で補間して正規化する
        };

        // 時刻 t の値を out(components 個)に書く
        void evaluate_sampler( const sampler_keys& keys, float t, float* out )
        {
            const std::span<const float> times = keys.times;
            const u32 components = keys.components;
            const bool cubic = keys.interpolation == fastgltf::AnimationInterpolation::CubicSpline;
            const std::size_t stride = cubic ? components * 3u : components;   // CUBICSPLINE: 入りの接線、値、出の接線
            const std::size_t value_offset = cubic ? components : 0u;
            const auto value_at = [ & ]( std::size_t key ) { return keys.values.data() + key * stride + value_offset; };
            const std::size_t last = times.size() - 1;
            if( times.size() == 1 || t <= times[ 0 ] || t >= times[ last ] )
            {
                const float* v = value_at( t >= times[ last ] ? last : 0 );
                std::copy( v, v + components, out );
                return;
            }
            const std::size_t k = static_cast<std::size_t>( std::upper_bound( times.begin(), times.end(), t ) - times.begin() ) - 1;
            const float t0 = times[ k ];
            const float dt = times[ k + 1 ] - t0;
            const float u = dt > 0.0f ? ( t - t0 ) / dt : 0.0f;
            const float* a = value_at( k );
            const float* b = value_at( k + 1 );
            if( keys.interpolation == fastgltf::AnimationInterpolation::Step )
            {
                std::copy( a, a + components, out );
                return;
            }
            if( cubic )
            {
                // エルミート補間(glTF の決まり: 接線に区間の長さを掛ける)
                const float* out_tangent = a + components;
                const float* in_tangent = b - components;
                const float u2 = u * u;
                const float u3 = u2 * u;
                for( u32 c = 0; c < components; ++c )
                {
                    out[ c ] = ( 2 * u3 - 3 * u2 + 1 ) * a[ c ] + ( u3 - 2 * u2 + u ) * dt * out_tangent[ c ] + ( -2 * u3 + 3 * u2 ) * b[ c ] +
                               ( u3 - u2 ) * dt * in_tangent[ c ];
                }
            }
            else if( keys.rotation )
            {
                const glm::quat q = glm::slerp( glm::quat( a[ 3 ], a[ 0 ], a[ 1 ], a[ 2 ] ), glm::quat( b[ 3 ], b[ 0 ], b[ 1 ], b[ 2 ] ), u );
                out[ 0 ] = q.x;
                out[ 1 ] = q.y;
                out[ 2 ] = q.z;
                out[ 3 ] = q.w;
            }
            else
            {
                for( u32 c = 0; c < components; ++c )
                {
                    out[ c ] = a[ c ] + ( b[ c ] - a[ c ] ) * u;
                }
            }
            if( keys.rotation )
            {
                const float length = std::sqrt( out[ 0 ] * out[ 0 ] + out[ 1 ] * out[ 1 ] + out[ 2 ] * out[ 2 ] + out[ 3 ] * out[ 3 ] );
                for( u32 c = 0; c < 4 && length > 0.0f; ++c )
                {
                    out[ c ] /= length;
                }
            }
        }

        // スケルトンのジョイントとブレンドシェイプの重みを動かすアニメーションを、等間隔(rate)にサンプルし直す。
        // node_morphs: ノード → そのノードのブレンドシェイプのターゲット(weights のチャンネルが指す)
        class animation_importer
        {
        public:
            animation_importer( const fastgltf::Asset& document, const std::vector<i32>& node_to_joint, const std::vector<morph_range>& node_morphs,
                                float scale, float rate )
                : m_asset( document ), m_node_to_joint( node_to_joint ), m_node_morphs( node_morphs ), m_scale( scale ), m_rate( rate )
            {
            }

            // スケルトンのジョイントの移動・回転・拡大とブレンドシェイプの重み以外のチャンネルは読み飛ばし、skipped に数える
            std::vector<animation_data> run( u32& skipped )
            {
                std::vector<animation_data> animations;
                for( std::size_t a = 0; a < m_asset.animations.size(); ++a )
                {
                    animation_data out = import_animation( a );
                    if( !out.channels.empty() )
                    {
                        animations.push_back( std::move( out ) );
                    }
                }
                skipped = m_skipped;
                return animations;
            }

        private:
            using property = asset::animation_format::property;
            struct keys
            {
                std::vector<float> times;
                std::vector<float> values;   // ジョイントの成分(重みのチャンネルは使うたびに読む)
            };

            animation_data import_animation( std::size_t index )
            {
                const fastgltf::Animation& source = m_asset.animations[ index ];
                m_keys.assign( source.samplers.size(), {} );
                m_seen.clear();
                float duration = 0.0f;
                for( std::size_t i = 0; i < source.samplers.size(); ++i )
                {
                    fastgltf::iterateAccessor<float>( m_asset, m_asset.accessors[ source.samplers[ i ].inputAccessor ],
                                                      [ & ]( float t ) { m_keys[ i ].times.push_back( t ); } );
                    if( !m_keys[ i ].times.empty() )
                    {
                        duration = std::max( duration, m_keys[ i ].times.back() );
                    }
                }
                animation_data out;
                out.name = source.name.empty() ? std::format( "animation{}", index ) : std::string( source.name );
                out.duration = duration;
                out.frame_count = resampled_frame_count( duration, m_rate );
                for( const fastgltf::AnimationChannel& channel : source.channels )
                {
                    if( channel.path == fastgltf::AnimationPath::Weights )
                    {
                        add_morph_channel( source, channel, out );
                    }
                    else
                    {
                        add_joint_channel( source, channel, out );
                    }
                }
                return out;
            }

            static float frame_time( const animation_data& out, u32 f ) noexcept { return cook::frame_time( out.duration, out.frame_count, f ); }

            bool seen( std::pair<u16, property> id ) const { return std::find( m_seen.begin(), m_seen.end(), id ) != m_seen.end(); }

            // ブレンドシェイプの重み: 出力はキーごとにターゲットの数だけ並ぶ。ターゲットごとのトラックにする
            void add_morph_channel( const fastgltf::Animation& source, const fastgltf::AnimationChannel& channel, animation_data& out )
            {
                const morph_range morph = channel.nodeIndex && *channel.nodeIndex < m_node_morphs.size() ? m_node_morphs[ *channel.nodeIndex ] : morph_range{};
                if( morph.count == 0 || channel.samplerIndex >= source.samplers.size() || seen( { static_cast<u16>( morph.first ), property::morph_weight } ) )
                {
                    ++m_skipped;
                    return;
                }
                const fastgltf::AnimationSampler& sampler = source.samplers[ channel.samplerIndex ];
                const keys& k = m_keys[ channel.samplerIndex ];
                std::vector<float> values;
                fastgltf::iterateAccessor<float>( m_asset, m_asset.accessors[ sampler.outputAccessor ], [ & ]( float v ) { values.push_back( v ); } );
                const bool cubic = sampler.interpolation == fastgltf::AnimationInterpolation::CubicSpline;
                if( k.times.empty() || values.size() != k.times.size() * morph.count * ( cubic ? 3u : 1u ) )
                {
                    ++m_skipped;
                    return;
                }
                std::vector<animation_data::channel> tracks( morph.count );
                for( u32 t = 0; t < morph.count; ++t )
                {
                    tracks[ t ].joint = static_cast<u16>( morph.first + t );
                    tracks[ t ].target = property::morph_weight;
                    tracks[ t ].values.resize( out.frame_count );
                    m_seen.push_back( { tracks[ t ].joint, property::morph_weight } );
                }
                std::vector<float> frame( morph.count );
                for( u32 f = 0; f < out.frame_count; ++f )
                {
                    evaluate_sampler( { .times = k.times, .values = values, .components = morph.count, .interpolation = sampler.interpolation }, frame_time( out, f ),
                                      frame.data() );
                    for( u32 m = 0; m < morph.count; ++m )
                    {
                        tracks[ m ].values[ f ] = frame[ m ];
                    }
                }
                for( animation_data::channel& c : tracks )
                {
                    out.channels.push_back( std::move( c ) );
                }
            }

            // ジョイントの移動・回転・拡大(同じジョイント・同じ成分は最初のものだけ)
            void add_joint_channel( const fastgltf::Animation& source, const fastgltf::AnimationChannel& channel, animation_data& out )
            {
                const bool supported = channel.path == fastgltf::AnimationPath::Translation || channel.path == fastgltf::AnimationPath::Rotation ||
                                       channel.path == fastgltf::AnimationPath::Scale;
                const i32 joint = channel.nodeIndex && *channel.nodeIndex < m_node_to_joint.size() ? m_node_to_joint[ *channel.nodeIndex ] : -1;
                if( !supported || joint < 0 || channel.samplerIndex >= source.samplers.size() )
                {
                    ++m_skipped;
                    return;
                }
                const property target = channel.path == fastgltf::AnimationPath::Translation ? property::translation
                                        : channel.path == fastgltf::AnimationPath::Rotation  ? property::rotation
                                                                                             : property::scale;
                const std::pair<u16, property> id{ static_cast<u16>( joint ), target };
                if( seen( id ) )
                {
                    return;
                }
                m_seen.push_back( id );

                const fastgltf::AnimationSampler& sampler = source.samplers[ channel.samplerIndex ];
                const u32 components = asset::animation_format::component_count( target );
                const keys& k = joint_keys( sampler, m_keys[ channel.samplerIndex ], components );
                const bool cubic = sampler.interpolation == fastgltf::AnimationInterpolation::CubicSpline;
                if( k.times.empty() || k.values.size() != k.times.size() * components * ( cubic ? 3u : 1u ) )
                {
                    ++m_skipped;
                    return;
                }
                const sampler_keys sampled{ .times = k.times,
                                            .values = k.values,
                                            .components = components,
                                            .interpolation = sampler.interpolation,
                                            .rotation = target == property::rotation };
                animation_data::channel c;
                c.joint = static_cast<u16>( joint );
                c.target = target;
                c.values.resize( static_cast<std::size_t>( out.frame_count ) * components );
                for( u32 f = 0; f < out.frame_count; ++f )
                {
                    float* v = c.values.data() + static_cast<std::size_t>( f ) * components;
                    evaluate_sampler( sampled, frame_time( out, f ), v );
                    if( target == property::translation )
                    {
                        v[ 0 ] *= m_scale;
                        v[ 1 ] *= m_scale;
                        v[ 2 ] *= m_scale;
                    }
                    else if( target == property::rotation && f > 0 )
                    {
                        align_hemisphere( v - components, v );
                    }
                }
                out.channels.push_back( std::move( c ) );
            }

            // サンプラーの出力(ジョイントの成分)を読む(同じサンプラーは1回だけ)
            const keys& joint_keys( const fastgltf::AnimationSampler& sampler, keys& k, u32 components ) const
            {
                if( k.values.empty() )
                {
                    const fastgltf::Accessor& output = m_asset.accessors[ sampler.outputAccessor ];
                    if( components == 4 )
                    {
                        fastgltf::iterateAccessor<glm::vec4>( m_asset, output, [ & ]( glm::vec4 v ) { k.values.insert( k.values.end(), { v.x, v.y, v.z, v.w } ); } );
                    }
                    else
                    {
                        fastgltf::iterateAccessor<glm::vec3>( m_asset, output, [ & ]( glm::vec3 v ) { k.values.insert( k.values.end(), { v.x, v.y, v.z } ); } );
                    }
                }
                return k;
            }

            const fastgltf::Asset& m_asset;
            const std::vector<i32>& m_node_to_joint;
            const std::vector<morph_range>& m_node_morphs;
            float m_scale;
            float m_rate;
            std::vector<keys> m_keys;                           // 今のアニメーションのサンプラーごと
            std::vector<std::pair<u16, property>> m_seen;       // 今のアニメーションで書いたトラック
            u32 m_skipped = 0;
        };
    }

    // スキンのジョイントとその先祖(ルートまで)を、親が先になる順に並べる。node_to_joint: glTF のノード → ジョイント(無ければ -1)
    skeleton_data import_skeleton( const fastgltf::Asset& document, const fastgltf::Skin& skin, float scale, std::vector<i32>& node_to_joint )
    {
        const std::vector<i32> parents = node_parents( document );
        std::vector<bool> needed( document.nodes.size(), false );
        for( const std::size_t joint : skin.joints )
        {
            for( i32 n = static_cast<i32>( joint ); n >= 0 && !needed[ static_cast<std::size_t>( n ) ]; n = parents[ static_cast<std::size_t>( n ) ] )
            {
                needed[ static_cast<std::size_t>( n ) ] = true;
            }
        }

        skeleton_data skeleton;
        node_to_joint.assign( document.nodes.size(), -1 );
        const auto add = [ & ]( auto& self, std::size_t node ) -> void {
            if( node_to_joint[ node ] >= 0 )
            {
                return;
            }
            const i32 parent_node = parents[ node ];
            if( parent_node >= 0 )
            {
                self( self, static_cast<std::size_t>( parent_node ) );   // 親を先に
            }
            skeleton_data::joint j;
            j.parent = parent_node >= 0 ? node_to_joint[ static_cast<std::size_t>( parent_node ) ] : -1;
            j.name = std::string( document.nodes[ node ].name );
            if( const auto* trs = std::get_if<fastgltf::TRS>( &document.nodes[ node ].transform ) )   // DecomposeNodeMatrices で常に TRS
            {
                j.translation = glm::vec3( trs->translation[ 0 ], trs->translation[ 1 ], trs->translation[ 2 ] ) * scale;
                j.rotation = glm::normalize( glm::quat( trs->rotation[ 3 ], trs->rotation[ 0 ], trs->rotation[ 1 ], trs->rotation[ 2 ] ) );
                j.scale = glm::vec3( trs->scale[ 0 ], trs->scale[ 1 ], trs->scale[ 2 ] );
            }
            node_to_joint[ node ] = static_cast<i32>( skeleton.joints.size() );
            skeleton.joints.push_back( std::move( j ) );
        };
        for( std::size_t n = 0; n < document.nodes.size(); ++n )
        {
            if( needed[ n ] )
            {
                add( add, n );
            }
        }

        for( const std::size_t joint : skin.joints )
        {
            skeleton.skin_joints.push_back( static_cast<u32>( node_to_joint[ joint ] ) );
        }
        skeleton.inverse_bind.assign( skin.joints.size(), glm::mat4( 1.0f ) );
        if( skin.inverseBindMatrices )
        {
            fastgltf::iterateAccessorWithIndex<glm::mat4>( document, document.accessors[ *skin.inverseBindMatrices ], [ & ]( glm::mat4 m, std::size_t i ) {
                if( i < skeleton.inverse_bind.size() )
                {
                    m[ 3 ] = glm::vec4( glm::vec3( m[ 3 ] ) * scale, m[ 3 ].w );   // 拡大を移動に焼き込む
                    skeleton.inverse_bind[ i ] = m;
                }
            } );
        }
        return skeleton;
    }

    std::vector<animation_data> import_animations( const fastgltf::Asset& document, const std::vector<i32>& node_to_joint,
                                                   const std::vector<morph_range>& node_morphs, float scale, float rate, u32& skipped )
    {
        return animation_importer( document, node_to_joint, node_morphs, scale, rate ).run( skipped );
    }
}
