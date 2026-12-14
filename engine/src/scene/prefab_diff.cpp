// プレハブのインスタンスの差分: パーツの木、プレハブとの比べ方、作り直す・戻す・つながりを切る

#include "ne/scene/prefab.h"
#include "scene/component_access.h"

#include "ne/core/assert.h"
#include "ne/scene/components.h"
#include "ne/scene/hierarchy.h"

#include "prefab_tree.h"

#include <algorithm>
#include <unordered_set>

namespace ne::scene
{
    namespace
    {
        using namespace detail;

        // インスタンスのルート → 直下のパーツ(id の順)
        std::unordered_map<entt::entity, std::vector<entt::entity>> parts_by_instance( const entt::registry& registry )
        {
            std::unordered_map<entt::entity, std::vector<entt::entity>> out;
            for( const auto [ e, part ] : registry.view<prefab_part>().each() )
            {
                out[ part.instance() ].push_back( e );
            }
            for( auto& [ instance, parts ] : out )
            {
                std::ranges::sort( parts, [ & ]( entt::entity a, entt::entity b ) {
                    return registry.get<prefab_part>( a ).id() < registry.get<prefab_part>( b ).id();
                } );
            }
            return out;
        }

        void collect( const entt::registry& registry, const std::unordered_map<entt::entity, std::vector<entt::entity>>& index,
                      entt::entity instance, const prefab_path& prefix, part_tree& tree )
        {
            entity_ids& ids = tree.ids[ instance ];
            const auto parts = index.find( instance );
            if( parts == index.end() )
            {
                return;
            }
            for( const entt::entity part : parts->second )
            {
                prefab_path path = prefix;
                path.push_back( registry.get<prefab_part>( part ).id() );
                ids.emplace( static_cast<u32>( part ), path.back() );
                tree.parts.emplace( path, part );
                tree.paths.emplace( part, path );
                if( const prefab_instance* nested = registry.try_get<prefab_instance>( part ) )
                {
                    if( nested->built )
                    {
                        collect( registry, index, part, path, tree );
                    }
                    else
                    {
                        tree.unbuilt.emplace_back( path, part );
                    }
                }
            }
        }

        // 比べる片方のコンポーネントの値(無ければ nullptr)と、その中のエンティティを書く番号
        struct component_side
        {
            const void* value;
            const entity_ids& ids;
        };

        // 1 つのパーツの、1 つのコンポーネントの差分(prefab: プレハブの値、live: パーツの今の値)
        void compare_component( const component_info& c, const prefab_path& part, component_side prefab_side, component_side live_side,
                                std::vector<prefab_override>& out )
        {
            const void* prefab = prefab_side.value;
            const void* live = live_side.value;
            if( prefab != nullptr && live == nullptr )
            {
                out.push_back( { .part = part, .component = std::string( c.name ), .change = prefab_change::remove_component } );
            }
            else if( prefab == nullptr && live != nullptr )
            {
                out.push_back( { .part = part,
                                 .component = std::string( c.name ),
                                 .change = prefab_change::add_component,
                                 .value = override_text( *c.type, live, live_side.ids ) } );
            }
            else if( prefab != nullptr && live != nullptr )
            {
                for( const reflect::field_info& f : c.type->fields )
                {
                    std::string now = override_text( *f.type, f.in( live ), live_side.ids );
                    if( now != override_text( *f.type, f.in( prefab ), prefab_side.ids ) )
                    {
                        out.push_back( { .part = part,
                                         .component = std::string( c.name ),
                                         .field = std::string( f.name ),
                                         .change = prefab_change::set_field,
                                         .value = std::move( now ) } );
                    }
                }
            }
        }

        // パーツのエンティティ → パーツの id(パーツを作ったインスタンスの直下のパーツ。差分の JSON の中のエンティティを読むときに使う)
        std::unordered_map<u64, entt::entity> part_entities( const entity_ids& ids )
        {
            std::unordered_map<u64, entt::entity> out;
            for( const auto [ e, id ] : ids )
            {
                out.emplace( id, static_cast<entt::entity>( e ) );
            }
            return out;
        }

        // 一番外のルートのパーツを全部消す。パーツの下に足したエンティティは外して、パーツができるのを待たせる
        void destroy_parts( entt::registry& registry, entt::entity instance )
        {
            const part_tree tree = collect_part_tree( registry, instance );
            std::vector<entt::entity> parts;
            for( const auto& [ path, part ] : tree.parts )
            {
                parts.push_back( part );
                std::vector<entt::entity> added;
                for_each_child( registry, part, [ & ]( entt::entity child ) {
                    if( !tree.paths.contains( child ) )
                    {
                        added.push_back( child );
                    }
                } );
                for( const entt::entity child : added )
                {
                    detach( registry, child, false );   // 親から見たトランスフォームのまま、作り直したパーツの子に戻す
                    detail::scene_component_access::set_prefab_attachment( registry, child, instance, path );
                }
            }
            // 1 つずつ消す(範囲で消すと、親の後片付けが子の消えた transform を読む)。子のパーツは親と一緒に消える
            for( const entt::entity part : parts )
            {
                if( registry.valid( part ) )
                {
                    destroy_recursive( registry, part );
                }
            }
        }
    }

    const entity_ids& part_tree::ids_of( entt::entity instance ) const
    {
        static const entity_ids none;
        const auto it = ids.find( instance );
        return it != ids.end() ? it->second : none;
    }

    bool part_tree::under_unbuilt( const prefab_path& path ) const
    {
        return std::ranges::any_of( unbuilt, [ & ]( const auto& item ) {
            const prefab_path& root = item.first;
            return path.size() > root.size() && std::ranges::equal( root, std::span( path ).first( root.size() ) );
        } );
    }

    part_tree detail::collect_part_tree( const entt::registry& registry, entt::entity instance )
    {
        part_tree tree;
        collect( registry, parts_by_instance( registry ), instance, {}, tree );
        return tree;
    }

    std::unique_ptr<prefab_copy> detail::make_prefab_copy( const scene_asset& source, const component_registry& components )
    {
        if( source.get() == nullptr )
        {
            return nullptr;
        }
        auto copy = std::make_unique<prefab_copy>();
        copy->root = place_prefab( copy->registry, source );
        build_instances( copy->registry, components, false );
        copy->tree = collect_part_tree( copy->registry, copy->root );
        return copy;
    }

    struct prefab_baseline_cache::impl
    {
        struct baseline
        {
            scene_asset source;   // 持っている間はプレハブを捨てない(文書の場所を鍵にするので)
            std::unique_ptr<prefab_copy> copy;
        };
        std::unordered_map<const scene_document*, baseline> baselines;
        const component_registry* components = nullptr;
    };

    prefab_baseline_cache::prefab_baseline_cache() : m_impl( std::make_unique<impl>() ) {}
    prefab_baseline_cache::~prefab_baseline_cache() = default;

    const prefab_copy* prefab_baseline_cache::baseline( const scene_asset& source, const component_registry& components )
    {
        NE_ASSERT( m_impl->components == nullptr || m_impl->components == &components );   // 同じ登録で比べる
        m_impl->components = &components;
        const scene_document* document = source.get();
        if( document == nullptr )
        {
            return nullptr;
        }
        auto [ it, added ] = m_impl->baselines.try_emplace( document );
        if( added )
        {
            it->second = { .source = source, .copy = make_prefab_copy( source, components ) };
        }
        return it->second.copy.get();
    }

    std::vector<prefab_override> prefab_overrides( const entt::registry& registry, const component_registry& components, entt::entity instance,
                                                   prefab_baseline_cache* cache )
    {
        const prefab_instance* root = registry.try_get<prefab_instance>( instance );
        if( root == nullptr )
        {
            return {};
        }
        if( !root->built )
        {
            return root->overrides;   // まだパーツが無い(読み込み中)
        }
        std::unique_ptr<prefab_copy> owned;   // cache が無ければ、この呼び出しの間だけ持つ
        const prefab_copy* prefab = cache != nullptr ? cache->baseline( root->source, components )
                                                     : ( owned = make_prefab_copy( root->source, components ) ).get();
        if( prefab == nullptr )
        {
            return root->overrides;   // 読めなかった
        }
        const part_tree live = collect_part_tree( registry, instance );

        std::vector<prefab_override> overrides;
        for( const auto& [ path, original ] : prefab->tree.parts )
        {
            if( live.under_unbuilt( path ) )
            {
                continue;   // 中のプレハブを読み込み中(そのルートの差分を下で書く)
            }
            const auto part = live.parts.find( path );
            if( part == live.parts.end() )
            {
                // 消したパーツ。親のパーツも消したなら、親の差分だけを書く(子のパーツも一緒に消える)
                const auto parent = prefab->tree.paths.find( parent_of( prefab->registry, original ) );
                if( parent == prefab->tree.paths.end() || live.parts.contains( parent->second ) )
                {
                    overrides.push_back( { .part = path, .change = prefab_change::remove_part } );
                }
                continue;
            }
            const entity_ids& prefab_ids = prefab->tree.ids_of( prefab->registry.get<prefab_part>( original ).instance() );
            const entity_ids& live_ids = live.ids_of( registry.get<prefab_part>( part->second ).instance() );
            for( const component_info& c : components.components() )
            {
                compare_component( c, path, { c.find( prefab->registry, original ), prefab_ids }, { c.find( registry, part->second ), live_ids }, overrides );
            }
        }
        // 読み込み中の中のプレハブ: 持っている差分(中のプレハブのファイルの差分と、外から足したもの)を、そのまま外の差分として書く
        for( const auto& [ path, nested ] : live.unbuilt )
        {
            for( prefab_override o : registry.get<prefab_instance>( nested ).overrides )
            {
                o.part.insert( o.part.begin(), path.begin(), path.end() );
                overrides.push_back( std::move( o ) );
            }
        }
        return overrides;
    }

    void rebuild_prefab_instance( entt::registry& registry, const component_registry& components, entt::entity instance )
    {
        if( !registry.all_of<prefab_instance>( instance ) )
        {
            return;
        }
        std::vector<prefab_override> overrides = prefab_overrides( registry, components, instance );
        destroy_parts( registry, instance );
        prefab_instance& root = registry.get<prefab_instance>( instance );
        root.overrides = std::move( overrides );
        root.built = false;
    }

    void revert_prefab_instance( entt::registry& registry, const component_registry& components, entt::entity instance )
    {
        if( !registry.all_of<prefab_instance>( instance ) )
        {
            return;
        }
        rebuild_prefab_instance( registry, components, instance );
        registry.get<prefab_instance>( instance ).overrides.clear();
    }

    bool revert_prefab_override( entt::registry& registry, const component_registry& components, entt::entity part, std::string_view component,
                                 std::string_view field )
    {
        const std::optional<prefab_location> location = locate_prefab_part( registry, part );
        const component_info* info = components.find( component );
        if( !location || info == nullptr )
        {
            return false;
        }
        const prefab_instance* root = registry.try_get<prefab_instance>( location->instance );
        const std::unique_ptr<prefab_copy> prefab = root != nullptr ? make_prefab_copy( root->source, components ) : nullptr;
        if( prefab == nullptr )
        {
            return false;
        }
        const auto original = prefab->tree.parts.find( location->part );
        if( original == prefab->tree.parts.end() )
        {
            return false;
        }
        const void* before = info->find( prefab->registry, original->second );
        const entity_ids& prefab_ids = prefab->tree.ids_of( prefab->registry.get<prefab_part>( original->second ).instance() );
        const part_tree live = collect_part_tree( registry, location->instance );
        const auto parts = part_entities( live.ids_of( registry.get<prefab_part>( part ).instance() ) );
        const override_reader reader{ .parts = parts, .null_entity = components.types().find<entt::entity>()->null_entity };
        const std::string where = describe( { .part = location->part, .component = std::string( component ), .field = std::string( field ) } );

        if( !field.empty() )
        {
            void* value = info->get( registry, part );
            const reflect::field_info* f = info->type->find_field( field );
            if( before == nullptr || value == nullptr || f == nullptr )
            {
                return false;
            }
            const std::string text = override_text( *f->type, f->in( before ), prefab_ids );
            if( text == override_text( *f->type, f->in( value ), live.ids_of( registry.get<prefab_part>( part ).instance() ) ) )
            {
                return false;   // 上書きしていない
            }
            if( !read_override_text( reader, text, *f->type, f->in( value ), where ) )
            {
                return false;
            }
            info->touch( registry, part );
            return true;
        }
        if( before == nullptr )
        {
            if( info->find( registry, part ) == nullptr )
            {
                return false;
            }
            info->remove( registry, part );   // 足したコンポーネント
            return true;
        }
        const std::string text = override_text( *info->type, before, prefab_ids );
        info->assign( registry, part, [ & ]( void* value ) { read_override_text( reader, text, *info->type, value, where ); } );
        return true;
    }

    bool unpack_prefab_instance( entt::registry& registry, entt::entity instance )
    {
        const prefab_instance* root = registry.try_get<prefab_instance>( instance );
        if( root == nullptr || !root->built || registry.all_of<prefab_part>( instance ) )
        {
            return false;   // 読み込み中か、外のプレハブのパーツ(外のつながりを先に切る)
        }
        std::vector<entt::entity> parts;
        std::unordered_map<u64, entt::entity> by_id;
        for( const auto [ e, part ] : registry.view<prefab_part>().each() )
        {
            if( part.instance() == instance )
            {
                parts.push_back( e );
                by_id.emplace( part.id(), e );
            }
        }
        // 中のプレハブのパーツを待っているもの(中のプレハブを読み込み中)は、待つ先を中のプレハブのルートに移す(そのルートが一番外になる)
        for( const auto [ e, attachment ] : registry.view<prefab_attachment>().each() )
        {
            if( attachment.instance() != instance )
            {
                continue;
            }
            const prefab_path& path = attachment.part();
            const auto nested = path.size() > 1 ? by_id.find( path.front() ) : by_id.end();
            if( nested != by_id.end() && registry.all_of<prefab_instance>( nested->second ) )
            {
                detail::scene_component_access::set_prefab_attachment( registry, e, nested->second, prefab_path( path.begin() + 1, path.end() ) );
            }
            else
            {
                detail::scene_component_access::set_prefab_attachment( registry, e, entt::null, path );   // パーツが無い(次の build_prefab_instances() でルートにする)
            }
        }
        registry.remove<prefab_part>( parts.begin(), parts.end() );
        registry.remove<prefab_instance>( instance );
        return true;
    }
}
