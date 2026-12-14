// プレハブのインスタンス: 置く、パーツを作って差分を当てる、パーツを待つエンティティをつなぐ、パーツの場所

#include "ne/scene/prefab.h"
#include "scene/component_access.h"

#include "ne/core/log.h"
#include "ne/scene/components.h"
#include "ne/scene/hierarchy.h"

#include "prefab_tree.h"
#include "scene_json.h"

#include <algorithm>
#include <format>
#include <memory>
#include <unordered_map>

namespace ne::scene
{
    namespace
    {
        using namespace detail;
        using part_map = std::unordered_map<u64, entt::entity>;   // パーツの id → エンティティ(1 つのインスタンスの直下)

        // パーツに、そのパーツのコンポーネントの差分を1つ当てる
        void apply_component_override( entt::registry& registry, const component_registry& components, const override_reader& reader,
                                       const prefab_override& o, entt::entity part )
        {
            const bool report = reader.report;
            const component_info* info = components.find( o.component );
            const std::string where = describe( o );
            if( info == nullptr )
            {
                if( report )
                {
                    log_warning( "プレハブの差分 {} のコンポーネントが登録されていないので飛ばしました", where );
                }
                return;
            }
            switch( o.change )
            {
            case prefab_change::remove_component: info->remove( registry, part ); break;
            case prefab_change::add_component:
                info->assign( registry, part,
                              [ & ]( void* value ) { read_override_text( reader, o.value, *info->type, value, where ); } );
                break;
            case prefab_change::set_field:
            {
                void* value = info->get( registry, part );
                const reflect::field_info* f = info->type->find_field( o.field );
                if( value == nullptr || f == nullptr )
                {
                    if( report )
                    {
                        log_warning( "プレハブの差分 {} のコンポーネントか項目がありません(プレハブが変わった)ので飛ばしました", where );
                    }
                    return;
                }
                if( read_override_text( reader, o.value, *f->type, f->in( value ), where ) )
                {
                    info->touch( registry, part );
                }
                break;
            }
            case prefab_change::remove_part: break;   // apply_overrides() が最後にまとめて消す
            }
        }

        // 作ったばかりのパーツ(parts)に差分を当てる。中のプレハブのパーツを指すものは、そのルートの差分の後ろに足す(後で当たる)
        void apply_overrides( entt::registry& registry, const component_registry& components, const std::vector<prefab_override>& overrides,
                              const override_reader& reader )
        {
            const part_map& parts = reader.parts;
            const bool report = reader.report;
            std::vector<entt::entity> removed;
            for( const prefab_override& o : overrides )
            {
                const auto part = o.part.empty() ? parts.end() : parts.find( o.part.front() );
                if( part == parts.end() )
                {
                    if( report )
                    {
                        log_warning( "プレハブの差分 {} のパーツがありません(プレハブが変わった)ので飛ばしました", describe( o ) );
                    }
                    continue;
                }
                if( o.part.size() > 1 )
                {
                    prefab_instance* nested = registry.try_get<prefab_instance>( part->second );
                    if( nested == nullptr || nested->built )
                    {
                        if( report )
                        {
                            log_warning( "プレハブの差分 {} のパーツはプレハブのインスタンスではない(プレハブが変わった)ので飛ばしました", describe( o ) );
                        }
                        continue;
                    }
                    prefab_override inner = o;
                    inner.part.erase( inner.part.begin() );
                    nested->overrides.push_back( std::move( inner ) );
                    continue;
                }
                if( o.change == prefab_change::remove_part )
                {
                    removed.push_back( part->second );
                    continue;
                }
                apply_component_override( registry, components, reader, o, part->second );
            }
            for( const entt::entity e : removed )
            {
                if( registry.valid( e ) )
                {
                    destroy_recursive( registry, e );
                }
            }
        }

        // 1 つのルートのパーツを作る。作れたら true
        bool build_instance( entt::registry& registry, const component_registry& components, entt::entity root, u32 null_entity, bool report )
        {
            prefab_instance& instance = registry.get<prefab_instance>( root );
            instance.built = true;   // 失敗しても、毎フレーム試し直さない(差分は持ったまま保存する)
            const scene_asset source = instance.source;
            const scene_document* document = source.get();
            if( document == nullptr )
            {
                if( report )
                {
                    log_warning( "プレハブ {} を読めないので、パーツを作りません", source.id().to_string() );
                }
                return false;
            }
            auto loaded = instantiate( *document, registry, components, root );
            if( !loaded )
            {
                if( report )
                {
                    log_warning( "プレハブ {} のパーツを作れません: {}", source.id().to_string(), loaded.error().message );
                }
                return false;
            }
            if( report )
            {
                for( const std::string& warning : loaded.value().warnings )
                {
                    log_warning( "プレハブ {}: {}", source.id().to_string(), warning );
                }
            }
            part_map parts;
            for( std::size_t i = 0; i < loaded.value().entities.size(); ++i )
            {
                const entt::entity part = loaded.value().entities[ i ];
                detail::scene_component_access::set_prefab_part( registry, part, root, document->file_id( i ) );
                parts.emplace( document->file_id( i ), part );
            }
            // 差分は作った後は使わない(保存のときにパーツから求め直す)。当てる間に prefab_instance が動くのでコピーしてから当てる
            const std::vector<prefab_override> overrides = std::move( registry.get<prefab_instance>( root ).overrides );
            registry.get<prefab_instance>( root ).overrides.clear();
            apply_overrides( registry, components, overrides, { .parts = parts, .null_entity = null_entity, .report = report } );
            return true;
        }

        enum class lookup : u8
        {
            found,
            waiting,   // 途中のプレハブのパーツをまだ作っていない(か、プレハブを読めない)
            missing,
        };

        // instance から part をたどる
        std::pair<lookup, entt::entity> follow( const entt::registry& registry, const part_lookup& parts, entt::entity instance, std::span<const u64> part )
        {
            entt::entity at = instance;
            for( const u64 id : part )
            {
                const prefab_instance* inside = registry.valid( at ) ? registry.try_get<prefab_instance>( at ) : nullptr;
                if( inside == nullptr )
                {
                    return { lookup::missing, entt::null };
                }
                if( !inside->built || inside->source.get() == nullptr )
                {
                    return { lookup::waiting, entt::null };
                }
                const entt::entity next = parts.find( at, id );
                if( next == entt::null )
                {
                    return { lookup::missing, entt::null };
                }
                at = next;
            }
            return { part.empty() ? lookup::missing : lookup::found, at };
        }

        // パーツを待っているエンティティを、できたパーツの子にする。つないだ(か、パーツが無いのであきらめた)数を返す
        std::size_t attach_waiting( entt::registry& registry, bool report )
        {
            std::vector<entt::entity> waiting;
            for( const entt::entity e : registry.view<prefab_attachment>() )
            {
                waiting.push_back( e );
            }
            if( waiting.empty() )
            {
                return 0;
            }
            const part_lookup parts( registry );   // つなぐ間はパーツが増えない
            std::size_t done = 0;
            for( const entt::entity e : waiting )
            {
                const prefab_attachment& attachment = registry.get<prefab_attachment>( e );
                const auto [ state, part ] = follow( registry, parts, attachment.instance(), attachment.part() );
                if( state == lookup::waiting )
                {
                    continue;
                }
                if( state == lookup::missing || !set_parent( registry, e, part, false ) )
                {
                    if( report )
                    {
                        log_warning( "パーツの下に足したエンティティ #{} の親のパーツがありません(プレハブが変わった)ので、ルートにしました", entt::to_entity( e ) );
                    }
                }
                registry.remove<prefab_attachment>( e );
                ++done;
            }
            return done;
        }
    }

    std::string detail::override_text( const reflect::type_info& type, const void* value, const entity_ids& ids )
    {
        json_writer writer( ids, true );
        writer.value( type, value );
        return std::move( writer.out() );
    }

    bool detail::read_override_text( const override_reader& r, std::string_view text, const reflect::type_info& type, void* value,
                                     std::string_view where )
    {
        const bool report = r.report;
        std::unique_ptr<yyjson_doc, doc_deleter> doc( yyjson_read( text.data(), text.size(), 0 ) );
        if( !doc )
        {
            if( report )
            {
                log_warning( "プレハブの差分 {} を JSON として読めません: {}", where, text );
            }
            return false;
        }
        std::vector<std::string> warnings;
        json_reader reader( r.parts, r.null_entity, warnings );
        reader.path() = std::string( where );
        const bool ok = reader.read( yyjson_doc_get_root( doc.get() ), type, value );
        if( report )
        {
            if( !ok )
            {
                log_warning( "プレハブの差分を当てられません: {}", reader.error() );
            }
            for( const std::string& warning : warnings )
            {
                log_warning( "プレハブの差分: {}", warning );
            }
        }
        return ok;
    }

    std::string detail::describe( const prefab_override& o )
    {
        std::string out = "[";
        for( std::size_t i = 0; i < o.part.size(); ++i )
        {
            out += std::format( "{}{}", i > 0 ? ", " : " ", o.part[ i ] );
        }
        out += o.part.empty() ? "]" : " ]";
        if( !o.component.empty() )
        {
            out += "." + o.component;
        }
        if( !o.field.empty() )
        {
            out += "." + o.field;
        }
        return out;
    }

    std::size_t detail::build_instances( entt::registry& registry, const component_registry& components, bool report )
    {
        const u32 null_entity = components.types().find<entt::entity>()->null_entity;
        std::size_t built = 0;
        for( ;; )
        {
            // 作る間に prefab_instance が増える(プレハブの中のプレハブ)ので、先に集める。増えたものは次の周で作る
            std::vector<entt::entity> pending;
            for( const auto [ e, instance ] : registry.view<prefab_instance>().each() )
            {
                if( !instance.built && ( instance.source.ready() || instance.source.failed() || !instance.source ) )
                {
                    pending.push_back( e );
                }
            }
            for( const entt::entity root : pending )
            {
                built += build_instance( registry, components, root, null_entity, report ) ? 1 : 0;
            }
            const std::size_t attached = attach_waiting( registry, report );
            if( pending.empty() && attached == 0 )
            {
                return built;
            }
        }
    }

    entt::entity place_prefab( entt::registry& registry, const scene_asset& prefab, entt::entity parent )
    {
        const entt::entity root = registry.create();
        registry.emplace<transform>( root );
        registry.emplace<prefab_instance>( root, prefab_instance{ .source = prefab } );
        if( parent != entt::null )
        {
            set_parent( registry, root, parent, false );
        }
        return root;
    }

    std::size_t build_prefab_instances( entt::registry& registry, const component_registry& components )
    {
        return build_instances( registry, components, true );
    }

    std::optional<prefab_location> locate_prefab_part( const entt::registry& registry, entt::entity part )
    {
        prefab_location location;
        entt::entity at = part;
        while( registry.valid( at ) )
        {
            const prefab_part* p = registry.try_get<prefab_part>( at );
            if( p == nullptr )
            {
                break;
            }
            location.part.push_back( p->id() );
            at = p->instance();
        }
        if( location.part.empty() || !registry.valid( at ) )
        {
            return std::nullopt;
        }
        std::ranges::reverse( location.part );
        location.instance = at;
        return location;
    }

    detail::part_lookup::part_lookup( const entt::registry& registry )
    {
        for( const auto [ e, p ] : registry.view<prefab_part>().each() )
        {
            m_parts.emplace( key{ p.instance(), p.id() }, e );
        }
    }

    entt::entity detail::part_lookup::find( entt::entity instance, u64 id ) const
    {
        const auto it = m_parts.find( key{ instance, id } );
        return it != m_parts.end() ? it->second : entt::null;
    }

    entt::entity find_prefab_part( const entt::registry& registry, entt::entity instance, std::span<const u64> part )
    {
        const auto [ state, e ] = follow( registry, part_lookup( registry ), instance, part );
        return state == lookup::found ? e : entt::null;
    }
}
