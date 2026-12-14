// 1 つのエンティティの中身をコピーして戻す(ne/scene/entity_state.h)。値の書き方と読み方は scene_json.h

#include "ne/scene/entity_state.h"

#include "scene_json.h"

#include <format>
#include <memory>

namespace ne::scene
{
    using namespace detail;

    const std::string* entity_state::find( std::string_view component ) const noexcept
    {
        for( const auto& [ name, value ] : components )
        {
            if( name == component )
            {
                return &value;
            }
        }
        return nullptr;
    }

    entity_state_codec::entity_state_codec( const entt::registry& registry )
    {
        for( const auto [ e ] : registry.storage<entt::entity>()->each() )
        {
            const u64 value = entt::to_integral( e );
            m_write.emplace( static_cast<u32>( e ), value );
            m_read.emplace( value, e );
        }
    }

    bool entity_state_codec::copy_field( entt::registry& registry, const component_registry& components, std::string_view component,
                                         std::optional<std::size_t> field, entt::entity from, entt::entity to ) const
    {
        const component_info* c = components.find( component );
        if( c == nullptr || from == to )
        {
            return false;
        }
        const void* source = c->find( registry, from );
        void* target = c->get( registry, to );
        if( source == nullptr || target == nullptr )
        {
            return false;
        }
        const reflect::type_info* type = c->type;
        if( field )
        {
            if( type->kind != reflect::kind::structure || *field >= type->fields.size() )
            {
                return false;
            }
            const reflect::field_info& f = type->fields[ *field ];
            type = f.type;
            source = f.in( source );
            target = f.in( target );
        }
        // JSON を通してコピーする(文字列・配列・アセットも、読み込みと同じ形で)
        json_writer writer( m_write, true );
        writer.value( *type, source );
        std::string& text = writer.out();
        yyjson_read_err error{};
        std::unique_ptr<yyjson_doc, doc_deleter> doc( yyjson_read_opts( text.data(), text.size(), 0, nullptr, &error ) );
        if( !doc )
        {
            return false;
        }
        std::vector<std::string> warnings;
        json_reader reader( m_read, components.types().find<entt::entity>()->null_entity, warnings );
        reader.path() = std::string( component );
        if( !reader.read( yyjson_doc_get_root( doc.get() ), *type, target ) )
        {
            return false;
        }
        c->touch( registry, to );
        return true;
    }

    void entity_state_codec::redirect( entt::entity from, entt::entity to )
    {
        if( const auto it = m_write.find( static_cast<u32>( from ) ); it != m_write.end() )
        {
            m_read[ it->second ] = to;
        }
    }

    entity_state entity_state_codec::capture( const entt::registry& registry, const component_registry& components, entt::entity e ) const
    {
        entity_state state;
        for( const component_info& c : components.components() )
        {
            if( const void* value = c.find( registry, e ) )
            {
                json_writer writer( m_write, true );
                writer.value( *c.type, value );
                state.components.emplace_back( std::string( c.name ), std::move( writer.out() ) );
            }
        }
        if( const prefab_instance* instance = registry.try_get<prefab_instance>( e ) )
        {
            prefab_instance copy;
            copy.source = instance->source;
            copy.overrides = instance->built ? prefab_overrides( registry, components, e ) : instance->overrides;
            copy.built = false;
            state.prefab = std::move( copy );
        }
        return state;
    }

    result<void> entity_state_codec::restore( const entity_state& state, entt::registry& registry, const component_registry& components,
                                              entt::entity e ) const
    {
        std::vector<std::string> warnings;
        json_reader reader( m_read, components.types().find<entt::entity>()->null_entity, warnings );
        for( const component_info& c : components.components() )
        {
            const std::string* text = state.find( c.name );
            if( text == nullptr )
            {
                if( c.find( registry, e ) != nullptr )
                {
                    c.remove( registry, e );
                }
                continue;
            }
            yyjson_read_err error{};
            std::unique_ptr<yyjson_doc, doc_deleter> doc(
                yyjson_read_opts( const_cast<char*>( text->data() ), text->size(), 0, nullptr, &error ) );
            if( !doc )
            {
                return make_error( std::format( "{} の値を読めません: {}", c.name, error.msg ) );
            }
            reader.path() = std::string( c.name );
            bool ok = true;
            c.assign( registry, e, [ & ]( void* value ) { ok = reader.read( yyjson_doc_get_root( doc.get() ), *c.type, value ); } );
            if( !ok )
            {
                return make_error( reader.error() );
            }
        }
        if( state.prefab && !registry.all_of<prefab_instance>( e ) )
        {
            registry.emplace<prefab_instance>( e, *state.prefab );
        }
        else if( !state.prefab && registry.all_of<prefab_instance>( e ) )
        {
            registry.remove<prefab_instance>( e );
        }
        return {};
    }
}
