// シーンのファイルを書く(save_scene)。形は ne/scene/scene_file.h、値の書き方は scene_json.h の json_writer。読む側は scene_file_load.cpp

#include "ne/scene/scene_file.h"

#include "ne/scene/hierarchy.h"
#include "ne/scene/prefab.h"

#include "scene_json.h"

#include <algorithm>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace ne::scene
{
    namespace
    {
        using namespace detail;

        bool has_component( const entt::registry& registry, const component_registry& components, entt::entity e )
        {
            return std::ranges::any_of( components.components(), [ & ]( const component_info& c ) { return c.find( registry, e ) != nullptr; } );
        }

        // 保存するエンティティを、親の後に子(子の並びの順)が来る順に並べる
        std::vector<entt::entity> saved_entities( const entt::registry& registry, const component_registry& components )
        {
            std::vector<entt::entity> candidates;
            for( const auto [ e ] : registry.storage<entt::entity>()->each() )
            {
                // プレハブのパーツは書かない(ルートの "prefab" に差分を書く)
                if( !registry.all_of<prefab_part>( e ) && ( has_component( registry, components, e ) || registry.all_of<prefab_instance>( e ) ) )
                {
                    candidates.push_back( e );
                }
            }
            // ルートの並びの順(子は親からたどるので、ここでの順はルートの書く順だけ決める)
            std::vector<std::pair<double, entt::entity>> keyed;
            keyed.reserve( candidates.size() );
            for( const entt::entity e : candidates )
            {
                keyed.emplace_back( root_order( registry, e ), e );
            }
            std::ranges::sort( keyed, []( const auto& a, const auto& b ) {
                return a.first != b.first ? a.first < b.first : entt::to_entity( a.second ) < entt::to_entity( b.second );
            } );
            for( std::size_t i = 0; i < keyed.size(); ++i )
            {
                candidates[ i ] = keyed[ i ].second;
            }
            const std::unordered_set<entt::entity> saved( candidates.begin(), candidates.end() );

            std::vector<entt::entity> ordered;
            ordered.reserve( candidates.size() );
            const auto visit = [ & ]( auto& self, entt::entity e ) -> void {
                ordered.push_back( e );
                for_each_child( registry, e, [ & ]( entt::entity child ) {
                    if( saved.contains( child ) )
                    {
                        self( self, child );
                    }
                } );
            };
            for( const entt::entity e : candidates )
            {
                const entt::entity parent = parent_of( registry, e );
                if( parent == entt::null || !saved.contains( parent ) )
                {
                    visit( visit, e );   // ルート(保存しない親の子も、ここではルートとして書く)
                }
            }
            return ordered;
        }

        // ファイルの中の id: 読んだときの id(file_id)を使う。無いか重なるものには、使っていない番号を順に付ける
        std::unordered_map<u32, u64> file_ids( const entt::registry& registry, const std::vector<entt::entity>& entities )
        {
            std::unordered_map<u32, u64> ids;
            std::unordered_set<u64> used;
            std::vector<entt::entity> unnumbered;
            for( const entt::entity e : entities )
            {
                const file_id* id = registry.try_get<file_id>( e );
                if( id != nullptr && used.insert( id->value() ).second )
                {
                    ids.emplace( static_cast<u32>( e ), id->value() );
                }
                else
                {
                    unnumbered.push_back( e );
                }
            }
            u64 next = 0;
            for( const entt::entity e : unnumbered )
            {
                while( used.contains( next ) )
                {
                    ++next;
                }
                used.insert( next );
                ids.emplace( static_cast<u32>( e ), next );
            }
            return ids;
        }

        // パーツの並び: 1 つなら数、入れ子なら [ 外, 中 ]
        void write_part( json_writer& writer, const prefab_path& part )
        {
            if( part.size() == 1 )
            {
                writer.number( part.front() );
                return;
            }
            std::string& out = writer.out();
            out += '[';
            for( std::size_t i = 0; i < part.size(); ++i )
            {
                out += i > 0 ? ", " : " ";
                writer.number( part[ i ] );
            }
            out += part.empty() ? "]" : " ]";
        }

        // パーツの下に足したエンティティの親: インスタンスのルート(保存するもの)の id と、パーツの並び
        std::optional<std::pair<u64, prefab_path>> part_parent( const entt::registry& registry, entt::entity e, const std::unordered_map<u32, u64>& ids )
        {
            prefab_location location;
            if( const prefab_attachment* waiting = registry.try_get<prefab_attachment>( e ) )
            {
                location = { .instance = waiting->instance(), .part = waiting->part() };   // パーツができるのを待っている
            }
            else if( auto found = locate_prefab_part( registry, parent_of( registry, e ) ) )
            {
                location = std::move( *found );
            }
            const auto id = ids.find( static_cast<u32>( location.instance ) );
            if( location.instance == entt::null || location.part.empty() || id == ids.end() )
            {
                return std::nullopt;
            }
            return std::pair( id->second, std::move( location.part ) );
        }

        // "prefab": { "source": GUID, "overrides": [ ... ] }(scene/prefab.h)
        void write_prefab( json_writer& writer, const prefab_instance& instance, const std::vector<prefab_override>& overrides )
        {
            writer.key( "prefab" );
            writer.begin_object();
            writer.key( "source" );
            if( const guid id = instance.source.id() )
            {
                writer.string( id.to_string() );
            }
            else
            {
                writer.out() += "null";
            }
            writer.key( "overrides" );
            writer.begin_array();
            for( const prefab_override& o : overrides )
            {
                // 差分は1行に1つ
                writer.next_item();
                std::string& out = writer.out();
                out += "{ \"part\": ";
                write_part( writer, o.part );
                if( o.change == prefab_change::remove_part )
                {
                    out += ", \"remove\": \"entity\" }";
                    continue;
                }
                out += ", \"component\": ";
                writer.string( o.component );
                if( o.change == prefab_change::remove_component )
                {
                    out += ", \"remove\": true }";
                    continue;
                }
                if( o.change == prefab_change::set_field )
                {
                    out += ", \"field\": ";
                    writer.string( o.field );
                }
                out += ", \"value\": ";
                out += o.value.empty() ? std::string_view( "null" ) : std::string_view( o.value );   // 1 行の JSON のまま
                out += " }";
            }
            writer.end_array();
            writer.end_object();
        }
    }

    namespace
    {
        // e がプレハブのパーツで、その所有者(入れ子ならたどる)が instances のどれか(ルートから作り直されるので書かない)
        bool rebuilt_part( const entt::registry& registry, entt::entity e, const std::unordered_set<entt::entity>& instances )
        {
            while( registry.valid( e ) && registry.all_of<prefab_part>( e ) )
            {
                e = registry.get<prefab_part>( e ).instance();
                if( instances.contains( e ) )
                {
                    return true;
                }
            }
            return false;
        }

        // 書く: entities の順に。ids が file_ids() のものなら読んだときの id を保つ
        std::string write_entities( const entt::registry& registry, const component_registry& components, const std::vector<entt::entity>& entities,
                                    const std::unordered_map<u32, u64>& ids );
    }

    std::string save_entities( const entt::registry& registry, const component_registry& components, std::span<const entt::entity> roots )
    {
        std::vector<entt::entity> ordered;
        std::unordered_set<entt::entity> added;
        std::unordered_set<entt::entity> instances;   // プレハブのインスタンスとして書くもの
        const auto visit = [ & ]( auto& self, entt::entity e ) -> void {
            if( !registry.valid( e ) || !added.insert( e ).second )
            {
                return;
            }
            ordered.push_back( e );
            if( registry.all_of<prefab_instance>( e ) )
            {
                instances.insert( e );
            }
            for_each_child( registry, e, [ & ]( entt::entity child ) {
                if( !rebuilt_part( registry, child, instances ) )
                {
                    self( self, child );   // 普通の子か、パーツを普通のエンティティとして
                    return;
                }
                // 作り直すパーツは書かないが、その下に足したものは書く(親はパーツの並びで書く)
                const auto under = [ & ]( auto& below, entt::entity part ) -> void {
                    for_each_child( registry, part, [ & ]( entt::entity c ) {
                        if( registry.all_of<prefab_part>( c ) )
                        {
                            below( below, c );
                        }
                        else
                        {
                            self( self, c );
                        }
                    } );
                };
                under( under, child );
            } );
        };
        for( const entt::entity root : roots )
        {
            visit( visit, root );
        }
        // id は 0 から振り直す(読んだときの id はこのシーンのもの)
        std::unordered_map<u32, u64> ids;
        for( std::size_t i = 0; i < ordered.size(); ++i )
        {
            ids.emplace( static_cast<u32>( ordered[ i ] ), static_cast<u64>( i ) );
        }
        return write_entities( registry, components, ordered, ids );
    }

    std::string save_scene( const entt::registry& registry, const component_registry& components, std::vector<entt::entity>* saved )
    {
        const std::vector<entt::entity> entities = saved_entities( registry, components );
        if( saved != nullptr )
        {
            *saved = entities;
        }
        return write_entities( registry, components, entities, file_ids( registry, entities ) );
    }

    namespace
    {
    std::string write_entities( const entt::registry& registry, const component_registry& components, const std::vector<entt::entity>& entities,
                                const std::unordered_map<u32, u64>& ids )
    {
        prefab_baseline_cache baselines;   // 同じプレハブのインスタンスは、比べる元を1回だけ作る

        json_writer writer( ids );
        writer.begin_object();
        writer.key( "format" );
        writer.string( scene_format );
        writer.key( "version" );
        writer.number( scene_version );
        writer.key( "entities" );
        writer.begin_array();
        for( const entt::entity e : entities )
        {
            writer.next_item();
            writer.begin_object();
            writer.key( "id" );
            writer.number( ids.at( static_cast<u32>( e ) ) );
            if( const auto parent = ids.find( static_cast<u32>( parent_of( registry, e ) ) ); parent != ids.end() )
            {
                writer.key( "parent" );
                writer.number( parent->second );
            }
            else if( auto part = part_parent( registry, e, ids ) )
            {
                writer.key( "parent" );
                writer.number( part->first );
                writer.key( "parent_part" );
                write_part( writer, part->second );
            }
            if( const prefab_instance* instance = registry.try_get<prefab_instance>( e ) )
            {
                write_prefab( writer, *instance, prefab_overrides( registry, components, e, &baselines ) );
            }
            writer.key( "components" );
            writer.begin_object();
            for( const component_info& c : components.components() )
            {
                if( const void* value = c.find( registry, e ) )
                {
                    writer.key( c.name );
                    writer.structure( *c.type, value );
                }
            }
            writer.end_object();
            writer.end_object();
        }
        writer.end_array();
        writer.end_object();
        writer.out() += '\n';
        return std::move( writer.out() );
    }
    }
}
