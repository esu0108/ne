#include "ne/anim/animation_world.h"

#include "ne/anim/joint_attachments.h"
#include "ne/anim/spring_bones.h"

#include "ne/scene/frame_schedule.h"

#include "ne/job/job.h"
#include "ne/scene/components.h"
#include "ne/scene/scene.h"

#include "anim/pose_access.h"

#include <entt/entity/registry.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace ne::anim
{
    namespace
    {
        // ブレンドシェイプの重みを混ぜる作業領域(pose_scratch の一部。下の blend_morphs() が使う)
        struct morph_scratch
        {
            std::vector<std::optional<float>> layer;   // 1 つのレイヤーの重み(トラックのあるターゲットだけに値がある)
            std::vector<float> sum;     // 重み付きの和
            std::vector<float> total;   // ターゲットごとのレイヤーの重みの和(トラックのあるレイヤーだけで混ぜる)
        };

        // スレッドごとの作業領域
        struct pose_scratch
        {
            std::vector<joint_transform> layer;   // 1 つのレイヤーのポーズ
            std::vector<joint_transform> sum;     // 重み付きの和
            morph_scratch morphs;
        };

        // 混ぜるレイヤーのクリップ: 読み込みが終わっていて、このスケルトン(スケルトンなしなら無効な GUID)のもので、重みがある。無ければ nullptr
        const clip* active_clip( const animation_layer& layer, const guid& skeleton_id )
        {
            const clip* c = layer.clip.get();
            return c != nullptr && c->skeleton_id == skeleton_id && layer.weight > 0.0f ? c : nullptr;
        }

        // レイヤーの時間とフェードを進める。消えたレイヤーを取り除く(skeleton_id: animator のスケルトン。スケルトンなしなら無効な GUID)
        void advance( animator& a, const guid& skeleton_id, float delta_time )
        {
            for( animation_layer& layer : a.layers )
            {
                if( layer.fade_speed > 0.0f )
                {
                    const float step = layer.fade_speed * delta_time;
                    layer.weight = layer.weight < layer.target_weight ? std::min( layer.weight + step, layer.target_weight )
                                                                      : std::max( layer.weight - step, layer.target_weight );
                }
                const clip* c = layer.clip.get();
                if( c == nullptr || c->skeleton_id != skeleton_id )
                {
                    continue;
                }
                layer.time += delta_time * layer.speed;
                if( layer.loop && c->duration > 0.0f )
                {
                    layer.time = std::fmod( layer.time, c->duration );
                    if( layer.time < 0.0f )
                    {
                        layer.time += c->duration;
                    }
                }
                else
                {
                    layer.time = std::clamp( layer.time, 0.0f, c->duration );
                }
            }
            std::erase_if( a.layers, []( const animation_layer& l ) { return l.target_weight <= 0.0f && l.weight <= 0.0f; } );
        }

        // ポーズを重み付きで足す(回転は和の向きとそろえる。最初の 1 つで向きが決まる)
        void accumulate( std::span<joint_transform> sum, std::span<const joint_transform> pose, float weight )
        {
            for( std::size_t i = 0; i < sum.size(); ++i )
            {
                sum[ i ].translation += pose[ i ].translation * weight;
                sum[ i ].scale += pose[ i ].scale * weight;
                const glm::quat r = pose[ i ].rotation;
                sum[ i ].rotation += ( glm::dot( sum[ i ].rotation, r ) < 0.0f ? -r : r ) * weight;
            }
        }

        // ブレンドシェイプの重みをレイヤーの重みで混ぜて weights に書く。重みのトラックを持つレイヤーだけで混ぜ、どのレイヤーも持たないターゲットは書かない
        // (レイヤーの重みの合計が 1 未満なら、残りの重みは 0 として混ぜる: フェードで 0 へ)
        void blend_morphs( const animator& a, const guid& skeleton_id, morph_scratch& work, scene::morph_weights& weights )
        {
            u32 count = 0;
            for( const animation_layer& layer : a.layers )
            {
                if( const clip* c = active_clip( layer, skeleton_id ) )
                {
                    count = std::max( count, c->morph_count );
                }
            }
            if( count == 0 )
            {
                return;
            }
            work.sum.assign( count, 0.0f );
            work.total.assign( count, 0.0f );
            for( const animation_layer& layer : a.layers )
            {
                const clip* c = active_clip( layer, skeleton_id );
                if( c == nullptr || c->morph_count == 0 )
                {
                    continue;
                }
                work.layer.assign( count, std::nullopt );
                c->sample( layer.time, {}, work.layer );
                for( u32 i = 0; i < count; ++i )
                {
                    if( work.layer[ i ] )
                    {
                        work.sum[ i ] += *work.layer[ i ] * layer.weight;
                        work.total[ i ] += layer.weight;
                    }
                }
            }
            for( u32 i = 0; i < count; ++i )
            {
                if( work.total[ i ] > 0.0f )
                {
                    weights.set( i, work.sum[ i ] / std::max( work.total[ i ], 1.0f ) );   // 重みの合計が 1 未満なら残りは 0 へ(フェード)
                }
            }
        }

        void normalize( std::span<joint_transform> sum, float total )
        {
            const float inverse = 1.0f / total;
            for( joint_transform& j : sum )
            {
                j.translation *= inverse;
                j.scale *= inverse;
                const float length = glm::length( j.rotation );
                j.rotation = length > 1e-12f ? j.rotation / length : glm::quat( 1.0f, 0.0f, 0.0f, 0.0f );
            }
        }

        // レイヤーを重みで混ぜたポーズを p に書く(レイヤーが無ければ初期のポーズ。重みの合計が 1 未満なら、残りの重みで初期のポーズを混ぜる: フェード)
        void blend_pose( const animator& a, const skeleton& skel, pose_scratch& work, detail::pose_data& p )
        {
            // 混ぜるレイヤー(読み込みが終わっていて、このスケルトンのクリップで、重みがあるもの)
            std::size_t active = 0;
            const animation_layer* only = nullptr;
            float total = 0.0f;
            for( const animation_layer& layer : a.layers )
            {
                if( active_clip( layer, skel.id ) != nullptr )
                {
                    ++active;
                    only = &layer;
                    total += layer.weight;
                }
            }

            work.layer.assign( skel.rest.begin(), skel.rest.end() );
            if( active == 1 && only->weight >= 1.0f )
            {
                only->clip.get()->sample( only->time, work.layer );   // 1 つだけで全部の重みなら混ぜない
            }
            else if( active > 0 )
            {
                work.sum.assign( skel.joint_count(), joint_transform{ glm::vec3( 0.0f ), glm::quat( 0.0f, 0.0f, 0.0f, 0.0f ), glm::vec3( 0.0f ) } );
                for( const animation_layer& layer : a.layers )
                {
                    const clip* c = active_clip( layer, skel.id );
                    if( c == nullptr )
                    {
                        continue;
                    }
                    work.layer.assign( skel.rest.begin(), skel.rest.end() );
                    c->sample( layer.time, work.layer );
                    accumulate( work.sum, work.layer, layer.weight );
                }
                if( total < 1.0f )
                {
                    accumulate( work.sum, skel.rest, 1.0f - total );   // 残りの重みは初期のポーズ(フェードの入りと出)
                }
                normalize( work.sum, std::max( total, 1.0f ) );
                std::swap( work.layer, work.sum );
            }
            std::copy( work.layer.begin(), work.layer.end(), p.local.begin() );
            local_to_model( skel, p.local, p.model );
            skin_matrices( skel, p.model, p.skin );
        }
    }

    struct animation_world::impl
    {
        struct work_item
        {
            animator* anim;
            detail::pose_data* pose_out;         // スケルトンなしなら nullptr
            scene::morph_weights* morphs_out;    // ブレンドシェイプの重みのトラックが無ければ nullptr
        };

        impl( scene::scene& world, job::scheduler& scheduler ) : registry( world.registry() ), jobs( scheduler ), scratch( scheduler.thread_count() ) {}

        void attach_outputs();
        void collect_work();
        void update( float delta_time );

        entt::registry& registry;
        job::scheduler& jobs;
        std::vector<entt::entity> entities;
        std::vector<work_item> work_items;
        std::vector<pose_scratch> scratch;   // スレッドごと
        animation_statistics statistics;
    };

    animation_world::animation_world( scene::scene& world, job::scheduler& jobs ) : m_impl( std::make_unique<impl>( world, jobs ) ) {}

    animation_world::~animation_world() = default;

    void animation_world::update( float delta_time )
    {
        m_impl->update( delta_time );
    }

    const animation_statistics& animation_world::statistics() const noexcept
    {
        return m_impl->statistics;
    }

    // スケルトンが読み終わった animator に pose を、ブレンドシェイプのクリップを鳴らす animator に scene::morph_weights を付ける
    // (結果を書く先。ゲームスレッド)。処理するエンティティを entities に集める
    void animation_world::impl::attach_outputs()
    {
        entities.clear();
        for( const entt::entity e : registry.view<animator>() )
        {
            const animator& a = registry.get<animator>( e );
            if( a.skeleton && a.skeleton.get() == nullptr )
            {
                continue;   // スケルトンを読み込み中
            }
            if( a.skeleton )
            {
                (void)detail::pose_access::data( registry, e );
            }
            const bool morphs = std::any_of( a.layers.begin(), a.layers.end(), []( const animation_layer& l ) {
                const clip* c = l.clip.get();
                return c != nullptr && c->morph_count > 0;
            } );
            if( morphs && !registry.all_of<scene::morph_weights>( e ) )
            {
                registry.emplace<scene::morph_weights>( e );
            }
            entities.push_back( e );
        }
    }

    // 付け終わってから、結果を書くコンポーネントを指す(付けるとストレージの中身が動く)
    void animation_world::impl::collect_work()
    {
        work_items.clear();
        for( const entt::entity e : entities )
        {
            animator& a = registry.get<animator>( e );
            detail::pose_data* p = a.skeleton ? &detail::pose_access::data( registry, e ) : nullptr;
            if( p )
            {
                const skeleton& skel = *a.skeleton.get();
                p->local.resize( skel.joint_count() );
                p->model.resize( skel.joint_count() );
                p->skin.resize( skel.skin_joint_count() );
            }
            scene::morph_weights* morphs = registry.try_get<scene::morph_weights>( e );
            if( p || morphs )   // スケルトンもブレンドシェイプの重みも無い(クリップを読み込み中など)なら何もしない
            {
                work_items.push_back( { .anim = &a, .pose_out = p, .morphs_out = morphs } );
            }
        }
    }

    void animation_world::impl::update( float delta_time )
    {
        const auto start = std::chrono::steady_clock::now();
        delta_time = std::max( delta_time, 0.0f );

        attach_outputs();
        collect_work();

        // 並列: エンティティごとにポーズを作る(コンポーネントの中身だけを書く)
        jobs.parallel_for( static_cast<u32>( work_items.size() ), 4, [ & ]( job::range items, u32 thread_index ) {
            pose_scratch& work = scratch[ thread_index ];
            for( u32 i = items.begin; i < items.end; ++i )
            {
                const work_item& item = work_items[ i ];
                animator& a = *item.anim;
                const skeleton* skel_pointer = a.skeleton.get();
                const guid skeleton_id = skel_pointer ? skel_pointer->id : guid{};
                advance( a, skeleton_id, delta_time );
                if( item.morphs_out )
                {
                    blend_morphs( a, skeleton_id, work.morphs, *item.morphs_out );
                }
                if( item.pose_out == nullptr )
                {
                    continue;   // スケルトンなし
                }
                blend_pose( a, *skel_pointer, work, *item.pose_out );
            }
        } );

        statistics.animated = static_cast<u32>( work_items.size() );
        statistics.update_ms = std::chrono::duration<double, std::milli>( std::chrono::steady_clock::now() - start ).count();
    }

    void register_systems( scene::frame_schedule& schedule, animation_world& world, spring_bone_world* springs )
    {
        entt::registry& registry = world.m_impl->registry;
        schedule.add( scene::frame_stage::animation, [ &world ]( const scene::frame_info& frame ) { world.update( frame.delta_time ); } );
        schedule.add( scene::frame_stage::secondary_animation, [ &registry, springs ]( const scene::frame_info& frame ) {
            if( springs )
            {
                springs->update( frame.delta_time );
            }
            place_joint_attachments( registry );
        } );
    }
}
