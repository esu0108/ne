#include "entity_duplicate.h"

#include "ne/core/log.h"
#include "ne/scene/components.h"
#include "ne/scene/entity_state.h"
#include "ne/scene/hierarchy.h"
#include "ne/scene/prefab.h"

#include <charconv>
#include <cstddef>
#include <format>
#include <optional>
#include <set>
#include <unordered_set>
#include <utility>
#include <vector>

namespace ne::editor
{
    namespace
    {
        // " (n)" の n(無ければ無し)
        std::optional<u32> suffix_number( std::string_view name ) noexcept
        {
            if( name.size() < 4 || name.back() != ')' )
            {
                return std::nullopt;
            }
            const std::size_t open = name.rfind( " (" );
            if( open == std::string_view::npos || open + 3 > name.size() - 1 )
            {
                return std::nullopt;
            }
            const std::string_view digits = name.substr( open + 2, name.size() - 1 - ( open + 2 ) );
            u32 value = 0;
            const auto [ end, error ] = std::from_chars( digits.data(), digits.data() + digits.size(), value );
            if( error != std::errc() || end != digits.data() + digits.size() )
            {
                return std::nullopt;
            }
            return value;
        }

        // e がプレハブのパーツで、その所有者(入れ子ならたどる)が roots のどれか
        bool owned_by( const entt::registry& registry, entt::entity e, const std::unordered_set<entt::entity>& roots )
        {
            while( registry.valid( e ) && registry.all_of<scene::prefab_part>( e ) )
            {
                e = registry.get<scene::prefab_part>( e ).instance();
                if( roots.contains( e ) )
                {
                    return true;
                }
            }
            return false;
        }

        std::vector<std::string> sibling_names( const entt::registry& registry, entt::entity parent )
        {
            std::vector<std::string> names;
            const auto add = [ & ]( entt::entity e ) {
                if( const scene::entity_name* n = registry.try_get<scene::entity_name>( e ) )
                {
                    names.push_back( n->value );
                }
            };
            if( parent != entt::null )
            {
                scene::for_each_child( registry, parent, add );
            }
            else
            {
                for( const auto [ e ] : registry.storage<entt::entity>()->each() )
                {
                    if( scene::parent_of( registry, e ) == entt::null )
                    {
                        add( e );
                    }
                }
            }
            return names;
        }
    }

    std::string_view duplicate_base_name( std::string_view name ) noexcept
    {
        return suffix_number( name ) ? name.substr( 0, name.rfind( " (" ) ) : name;
    }

    std::string duplicate_name( std::string_view name, std::span<const std::string> siblings )
    {
        const std::string_view base = duplicate_base_name( name );
        std::set<u32> used;
        for( const std::string& s : siblings )
        {
            if( duplicate_base_name( s ) == base )
            {
                used.insert( suffix_number( s ).value_or( 0 ) );
            }
        }
        u32 number = 1;
        while( used.contains( number ) )
        {
            ++number;
        }
        return std::format( "{} ({})", base, number );
    }

    entt::entity duplicate_entity( entt::registry& registry, const scene::component_registry& components, entt::entity source )
    {
        if( !registry.valid( source ) )
        {
            return entt::null;
        }
        // コピーするものを親から順に(プレハブのインスタンスをコピーするなら、そのパーツはコピーしない。ルートから作り直される)
        struct node
        {
            entt::entity source;
            std::size_t parent;
        };
        constexpr std::size_t no_parent = ~std::size_t( 0 );
        scene::entity_state_codec codec( std::as_const( registry ) );
        std::vector<node> nodes{ { source, no_parent } };
        std::vector<scene::entity_state> states;
        std::unordered_set<entt::entity> instances;
        for( std::size_t i = 0; i < nodes.size(); ++i )
        {
            const entt::entity e = nodes[ i ].source;
            states.push_back( codec.capture( registry, components, e ) );
            if( states.back().prefab )
            {
                instances.insert( e );
            }
            scene::for_each_child( registry, e, [ & ]( entt::entity child ) {
                if( !owned_by( registry, child, instances ) )
                {
                    nodes.push_back( { child, i } );
                }
            } );
        }

        // コピーしたルートを入れる所(コピーしたものを作る前に。作ったものはしばらくルートなので)
        const entt::entity parent = scene::parent_of( registry, source );
        const entt::entity next = scene::child_at( registry, parent, scene::sibling_index( registry, source ) + 1 );

        std::vector<entt::entity> copies;
        copies.reserve( nodes.size() );
        for( const node& n : nodes )
        {
            copies.push_back( registry.create() );
            codec.redirect( n.source, copies.back() );
        }
        for( std::size_t i = 0; i < nodes.size(); ++i )
        {
            if( auto restored = codec.restore( states[ i ], registry, components, copies[ i ] ); !restored )
            {
                log_error( "複製できません: {}", restored.error().message );
            }
        }
        // 親子: コピーしたルートは元の直後に(ルートならルートの並びで)、子はコピーした親の子の並びの順に
        if( registry.all_of<scene::transform>( copies[ 0 ] ) )
        {
            if( parent != entt::null || next != entt::null )
            {
                (void)scene::set_parent( registry, copies[ 0 ], parent, false, next );
            }
            else
            {
                (void)scene::move_to_index( registry, copies[ 0 ], ~0u );
            }
        }
        for( std::size_t i = 1; i < nodes.size(); ++i )
        {
            (void)scene::set_parent( registry, copies[ i ], copies[ nodes[ i ].parent ], false );
        }
        if( const scene::entity_name* name = registry.try_get<scene::entity_name>( copies[ 0 ] ) )
        {
            std::vector<std::string> siblings = sibling_names( registry, parent );
            std::string renamed = duplicate_name( name->value, siblings );
            registry.replace<scene::entity_name>( copies[ 0 ], std::move( renamed ) );
        }
        return copies[ 0 ];
    }
}
