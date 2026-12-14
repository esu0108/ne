#pragma once

// エンティティの集まり(entt::sparse_set)の 2 つの使い方:
//
// - change_set: シグナルで「変わったもの」を記録し、後でまとめて反映して clear() する(scene・physics・audio・anim・エディタ)。
//   1 つにつき 1 回。消して同じ番号で作り直したもの(古い世代が残っている)は新しいほうに入れ替える。古いほうの後片付けは、
//   消すときのシグナル(on_destroy)でする。シーンを消して読み直す(エディタの再生を止める)と、同じフレームでこれが起きる
// - add_unique(): 消すまで追っているもの(物理の動いている物体・親子など)。消すときのシグナルで remove() するので、古い世代は残らない

#include <entt/entity/sparse_set.hpp>

#include <cstddef>

namespace ne::scene
{
    class change_set
    {
    public:
        void add( entt::entity e )
        {
            if( m_set.contains( e ) )
            {
                return;
            }
            if( const auto version = m_set.current( e ); version != entt::to_version( entt::entity( entt::tombstone ) ) )
            {
                m_set.remove( entt::entt_traits<entt::entity>::construct( entt::to_entity( e ), version ) );   // 古い世代
            }
            m_set.push( e );
        }
        void remove( entt::entity e ) { m_set.remove( e ); }
        bool contains( entt::entity e ) const { return m_set.contains( e ); }
        void clear() { m_set.clear(); }
        bool empty() const noexcept { return m_set.empty(); }
        std::size_t size() const noexcept { return m_set.size(); }
        auto begin() const noexcept { return m_set.begin(); }
        auto end() const noexcept { return m_set.end(); }

    private:
        entt::sparse_set m_set;
    };

    inline void add_unique( entt::sparse_set& set, entt::entity e )
    {
        if( !set.contains( e ) )
        {
            set.push( e );
        }
    }
}
