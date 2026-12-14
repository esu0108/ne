// シーンのファイルを読む(scene_document::parse、instantiate、load_scene)。形は ne/scene/scene_file.h、値の読み方は scene_json.h の json_reader。
// 書く側は scene_file_save.cpp

#include "ne/scene/scene_file.h"
#include "scene/component_access.h"

#include "ne/scene/hierarchy.h"
#include "ne/scene/prefab.h"

#include "scene_json.h"

#include <cstddef>
#include <format>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ne::scene
{
    namespace
    {
        using namespace detail;

        constexpr u32 no_parent = 0xFFFFFFFFu;

        ne::error located( std::string_view path, std::string_view message )
        {
            return make_error( std::format( "{}: {}", path, message ) );
        }

        ne::error mismatch( std::string_view path, std::string_view expected, const yyjson_val* v )
        {
            return located( path, std::format( "{}が要ります(書いてあるのは {})", expected, v ? yyjson_get_type_desc( v ) : "なし" ) );
        }

        // 全体の形: { "format": "ne.scene", "version": 1, "entities": [ ... ] }。entities を返す(ほかのバージョンは読まない)
        result<yyjson_val*> read_header( yyjson_val* root )
        {
            constexpr std::string_view where = "(ファイル)";
            if( !yyjson_is_obj( root ) )
            {
                return located( where, "全体はオブジェクトにしてください" );
            }
            yyjson_val* format = yyjson_obj_get( root, "format" );
            if( !yyjson_is_str( format ) || text_of( format ) != scene_format )
            {
                return located( where, std::format( "\"format\": \"{}\" がありません", scene_format ) );
            }
            yyjson_val* version = yyjson_obj_get( root, "version" );
            if( !yyjson_is_uint( version ) || yyjson_get_uint( version ) != scene_version )
            {
                return located( where, std::format( "\"version\" は {} にしてください", scene_version ) );
            }
            yyjson_val* entities = yyjson_obj_get( root, "entities" );
            if( !yyjson_is_arr( entities ) )
            {
                return located( where, "\"entities\" の配列がありません" );
            }
            return entities;
        }
    }

    // 読んだファイルと、エンティティの id・親(entities の中の番号)・コンポーネントの場所
    struct scene_document::parsed
    {
        struct entity
        {
            u64 id = 0;
            u32 parent = no_parent;
            prefab_path parent_part;            // 親がプレハブのインスタンスのルートなら、そのパーツ(空ならルートそのもの)
            yyjson_val* components = nullptr;   // 無ければ nullptr
            yyjson_val* prefab = nullptr;       // プレハブのインスタンスのルートなら "prefab"(形は確認してある)
        };

        std::unique_ptr<yyjson_doc, doc_deleter> doc;
        std::vector<entity> entities;
    };

    namespace
    {
        using parsed_entity = scene_document::parsed::entity;

        // パーツの並び: 0 以上の整数か、その空でない配列
        bool is_part( yyjson_val* v )
        {
            if( yyjson_is_uint( v ) )
            {
                return true;
            }
            if( !yyjson_is_arr( v ) || yyjson_arr_size( v ) == 0 )
            {
                return false;
            }
            std::size_t index = 0, count = 0;
            yyjson_val* id = nullptr;
            yyjson_arr_foreach( v, index, count, id )
            {
                if( !yyjson_is_uint( id ) )
                {
                    return false;
                }
            }
            return true;
        }

        prefab_path read_part( yyjson_val* v )
        {
            if( yyjson_is_uint( v ) )
            {
                return { yyjson_get_uint( v ) };
            }
            prefab_path part;
            std::size_t index = 0, count = 0;
            yyjson_val* id = nullptr;
            yyjson_arr_foreach( v, index, count, id )
            {
                part.push_back( yyjson_get_uint( id ) );
            }
            return part;
        }

        bool removes_part( yyjson_val* o )
        {
            yyjson_val* remove = yyjson_obj_get( o, "remove" );
            return yyjson_is_str( remove ) && text_of( remove ) == "entity";
        }

        // "prefab" の形: { "source": GUID の文字列か null, "overrides": [ { "part", "component", ("field",) "value" か "remove": true } か
        // { "part", "remove": "entity" } ] }
        result<void> check_prefab( yyjson_val* prefab, const std::string& where )
        {
            if( !yyjson_is_obj( prefab ) )
            {
                return mismatch( where, "オブジェクト", prefab );
            }
            yyjson_val* source = yyjson_obj_get( prefab, "source" );
            if( source != nullptr && !yyjson_is_null( source ) && ( !yyjson_is_str( source ) || !guid::parse( text_of( source ) ) ) )
            {
                return mismatch( where + ".source", "GUID の文字列", source );
            }
            yyjson_val* overrides = yyjson_obj_get( prefab, "overrides" );
            if( overrides == nullptr )
            {
                return {};
            }
            if( !yyjson_is_arr( overrides ) )
            {
                return mismatch( where + ".overrides", "配列", overrides );
            }
            std::size_t index = 0, count = 0;
            yyjson_val* o = nullptr;
            yyjson_arr_foreach( overrides, index, count, o )
            {
                const std::string at = std::format( "{}.overrides[{}]", where, index );
                if( !yyjson_is_obj( o ) )
                {
                    return mismatch( at, "オブジェクト", o );
                }
                if( !is_part( yyjson_obj_get( o, "part" ) ) )
                {
                    return mismatch( at + ".part", "0 以上の整数かその配列", yyjson_obj_get( o, "part" ) );
                }
                if( removes_part( o ) )
                {
                    continue;
                }
                if( !yyjson_is_str( yyjson_obj_get( o, "component" ) ) )
                {
                    return mismatch( at + ".component", "文字列", yyjson_obj_get( o, "component" ) );
                }
                yyjson_val* field = yyjson_obj_get( o, "field" );
                if( field != nullptr && !yyjson_is_str( field ) )
                {
                    return mismatch( at + ".field", "文字列", field );
                }
                if( !yyjson_is_true( yyjson_obj_get( o, "remove" ) ) && yyjson_obj_get( o, "value" ) == nullptr )
                {
                    return located( at, "\"value\" か \"remove\": true が要ります" );
                }
            }
            return {};
        }

        // 形を確認した "prefab" から、プレハブのインスタンスのルートを作る(プレハブの読み込みを始め、差分を持っておく)
        prefab_instance read_prefab( yyjson_val* prefab, const component_registry& components, std::size_t index, std::vector<std::string>& warnings )
        {
            prefab_instance instance;
            yyjson_val* source = yyjson_obj_get( prefab, "source" );
            if( yyjson_is_str( source ) )
            {
                const type_info* type = components.types().find<scene_asset>();
                if( type != nullptr && type->asset_load )
                {
                    type->asset_load( &instance.source, *guid::parse( text_of( source ) ) );
                }
                else
                {
                    warnings.push_back( std::format( "entities[{}].prefab: プレハブを読む関数が登録されていません(type_registry::asset_loader<scene_document>())", index ) );
                }
            }
            std::size_t i = 0, count = 0;
            yyjson_val* o = nullptr;
            yyjson_arr_foreach( yyjson_obj_get( prefab, "overrides" ), i, count, o )
            {
                if( removes_part( o ) )
                {
                    instance.overrides.push_back( { .part = read_part( yyjson_obj_get( o, "part" ) ), .change = prefab_change::remove_part } );
                    continue;
                }
                yyjson_val* field = yyjson_obj_get( o, "field" );
                const bool remove = yyjson_is_true( yyjson_obj_get( o, "remove" ) );
                instance.overrides.push_back( { .part = read_part( yyjson_obj_get( o, "part" ) ),
                                                .component = std::string( text_of( yyjson_obj_get( o, "component" ) ) ),
                                                .field = field != nullptr ? std::string( text_of( field ) ) : std::string(),
                                                .change = remove ? prefab_change::remove_component
                                                          : field != nullptr ? prefab_change::set_field
                                                                             : prefab_change::add_component,
                                                .value = remove ? std::string() : compact_text( yyjson_obj_get( o, "value" ) ) } );
            }
            return instance;
        }

        // id と components を読む
        result<void> read_entities( yyjson_val* list, std::vector<parsed_entity>& out, std::unordered_map<u64, u32>& index_of )
        {
            std::size_t index = 0, count = 0;
            yyjson_val* item = nullptr;
            yyjson_arr_foreach( list, index, count, item )
            {
                const std::string where = std::format( "entities[{}]", index );
                if( !yyjson_is_obj( item ) )
                {
                    return mismatch( where, "エンティティのオブジェクト", item );
                }
                yyjson_val* id = yyjson_obj_get( item, "id" );
                if( !yyjson_is_uint( id ) )
                {
                    return mismatch( where + ".id", "0 以上の整数", id );
                }
                yyjson_val* components = yyjson_obj_get( item, "components" );
                if( components != nullptr && !yyjson_is_obj( components ) )
                {
                    return mismatch( where + ".components", "オブジェクト", components );
                }
                yyjson_val* prefab = yyjson_obj_get( item, "prefab" );
                if( prefab != nullptr )
                {
                    if( auto checked = check_prefab( prefab, where + ".prefab" ); !checked )
                    {
                        return checked.error();
                    }
                }
                if( !index_of.emplace( yyjson_get_uint( id ), static_cast<u32>( index ) ).second )
                {
                    return located( where + ".id", std::format( "id {} が2回あります", yyjson_get_uint( id ) ) );
                }
                out.push_back( { .id = yyjson_get_uint( id ), .components = components, .prefab = prefab } );
            }
            return {};
        }

        // parent を読み、親子が輪になっていないかを確認する
        result<void> read_parents( yyjson_val* list, std::vector<parsed_entity>& entities, const std::unordered_map<u64, u32>& index_of )
        {
            for( std::size_t i = 0; i < entities.size(); ++i )
            {
                yyjson_val* parent = yyjson_obj_get( yyjson_arr_get( list, i ), "parent" );
                if( parent == nullptr || yyjson_is_null( parent ) )
                {
                    continue;
                }
                const std::string where = std::format( "entities[{}].parent", i );
                if( !yyjson_is_uint( parent ) )
                {
                    return mismatch( where, "0 以上の整数", parent );
                }
                const auto it = index_of.find( yyjson_get_uint( parent ) );
                if( it == index_of.end() )
                {
                    return located( where, std::format( "id {} のエンティティはありません", yyjson_get_uint( parent ) ) );
                }
                entities[ i ].parent = it->second;
                yyjson_val* part = yyjson_obj_get( yyjson_arr_get( list, i ), "parent_part" );
                if( part != nullptr )
                {
                    if( !is_part( part ) )
                    {
                        return mismatch( std::format( "entities[{}].parent_part", i ), "0 以上の整数かその配列", part );
                    }
                    if( entities[ it->second ].prefab == nullptr )
                    {
                        return located( std::format( "entities[{}].parent_part", i ), "親がプレハブのインスタンスではありません" );
                    }
                    entities[ i ].parent_part = read_part( part );
                }
            }
            for( std::size_t i = 0; i < entities.size(); ++i )
            {
                u32 at = entities[ i ].parent;
                for( std::size_t steps = 0; at != no_parent && steps <= entities.size(); ++steps, at = entities[ at ].parent )
                {
                    if( at == i )
                    {
                        return located( std::format( "entities[{}].parent", i ), "親子が輪になっています" );
                    }
                }
            }
            return {};
        }

        // 1 つのエンティティのコンポーネントを付ける
        bool assign_components( json_reader& reader, const component_registry& components, entt::registry& registry, entt::entity e,
                                std::size_t index, yyjson_val* list )
        {
            std::size_t c = 0, count = 0;
            yyjson_val* key = nullptr;
            yyjson_val* value = nullptr;
            yyjson_obj_foreach( list, c, count, key, value )
            {
                const std::string_view name = text_of( key );
                reader.path() = std::format( "entities[{}].components.{}", index, name );
                const component_info* info = components.find( name );
                if( info == nullptr )
                {
                    reader.warn( "登録されていないコンポーネントなので飛ばしました" );
                    continue;
                }
                bool ok = true;
                info->assign( registry, e, [ & ]( void* component ) { ok = reader.read( value, *info->type, component ); } );
                if( !ok )
                {
                    return false;
                }
            }
            return true;
        }
    }

    result<scene_document> scene_document::parse( std::string_view text )
    {
        yyjson_read_err error{};
        std::unique_ptr<yyjson_doc, doc_deleter> doc( yyjson_read_opts(
            const_cast<char*>( text.data() ), text.size(), YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS, nullptr, &error ) );
        if( !doc )
        {
            std::size_t line = 0, column = 0, character = 0;
            yyjson_locate_pos( text.data(), text.size(), error.pos, &line, &column, &character );
            return make_error( std::format( "シーンのファイルを JSON として読めません(行 {}、列 {}): {}", line, column, error.msg ) );
        }
        auto list = read_header( yyjson_doc_get_root( doc.get() ) );
        if( !list )
        {
            return list.error();
        }
        auto contents = std::make_shared<parsed>();
        std::unordered_map<u64, u32> index_of;
        if( auto read = read_entities( list.value(), contents->entities, index_of ); !read )
        {
            return read.error();
        }
        if( auto read = read_parents( list.value(), contents->entities, index_of ); !read )
        {
            return read.error();
        }
        contents->doc = std::move( doc );
        scene_document document;
        document.m_parsed = std::move( contents );
        return document;
    }

    result<scene_document> scene_document::load( std::vector<std::byte> file, const guid& )
    {
        return parse( std::string_view( reinterpret_cast<const char*>( file.data() ), file.size() ) );
    }

    std::size_t scene_document::entity_count() const noexcept
    {
        return m_parsed ? m_parsed->entities.size() : 0;
    }

    u64 scene_document::file_id( std::size_t index ) const noexcept
    {
        return m_parsed && index < m_parsed->entities.size() ? m_parsed->entities[ index ].id : 0;
    }

    result<loaded_scene> instantiate( const scene_document& document, entt::registry& registry, const component_registry& components,
                                      entt::entity parent )
    {
        const scene_document::parsed* contents = document.m_parsed.get();
        if( contents == nullptr )
        {
            return make_error( "空のシーンです(scene_document::parse() で作ってください)" );
        }
        loaded_scene loaded;
        loaded.entities.reserve( contents->entities.size() );
        std::unordered_map<u64, entt::entity> ids;
        for( const parsed_entity& entity : contents->entities )
        {
            loaded.entities.push_back( registry.create() );
            ids.emplace( entity.id, loaded.entities.back() );
        }
        const auto fail = [ & ]( ne::error failure ) -> result<loaded_scene> {
            registry.destroy( loaded.entities.begin(), loaded.entities.end() );   // 作りかけを消す
            return failure;
        };

        json_reader reader( ids, components.types().find<entt::entity>()->null_entity, loaded.warnings );
        for( std::size_t i = 0; i < contents->entities.size(); ++i )
        {
            const parsed_entity& entity = contents->entities[ i ];
            if( entity.components != nullptr && !assign_components( reader, components, registry, loaded.entities[ i ], i, entity.components ) )
            {
                return fail( make_error( reader.error() ) );
            }
            detail::scene_component_access::set_file_id( registry, loaded.entities[ i ], entity.id );   // 保存し直しても同じ id にする
            if( entity.prefab != nullptr )
            {
                registry.emplace_or_replace<prefab_instance>( loaded.entities[ i ], read_prefab( entity.prefab, components, i, loaded.warnings ) );
            }
        }
        // 親子は最後に、ファイルの順につなぐ(子の並びの順になる)。子の transform は親から見たトランスフォームのまま
        for( std::size_t i = 0; i < contents->entities.size(); ++i )
        {
            const entt::entity e = loaded.entities[ i ];
            const u32 parent_index = contents->entities[ i ].parent;
            if( parent_index != no_parent && !contents->entities[ i ].parent_part.empty() )
            {
                // パーツの下に足したもの: パーツができたら build_prefab_instances() がつなぐ
                detail::scene_component_access::set_prefab_attachment( registry, e, loaded.entities[ parent_index ], contents->entities[ i ].parent_part );
            }
            else if( parent_index != no_parent )
            {
                if( !set_parent( registry, e, loaded.entities[ parent_index ], false ) )
                {
                    return fail( located( std::format( "entities[{}].parent", i ), "親を持てません(transform がありません)" ) );
                }
            }
            else if( parent != entt::null && registry.all_of<transform>( e ) )
            {
                set_parent( registry, e, parent, false );   // transform の無いものは親を持てないので、そのまま
            }
        }
        append_roots( registry, loaded.entities );   // ルートはファイルの順に並べる(番号の順は作り直しで変わる)
        return loaded;
    }

    result<loaded_scene> instantiate( const scene_asset& prefab, entt::registry& registry, const component_registry& components,
                                      entt::entity parent )
    {
        const scene_document* document = prefab.get();
        if( document == nullptr )
        {
            return make_error( prefab.failed() ? "プレハブを読めませんでした" : "プレハブを読み込み中です" );
        }
        return instantiate( *document, registry, components, parent );
    }

    result<loaded_scene> load_scene( std::string_view text, entt::registry& registry, const component_registry& components,
                                     entt::entity parent )
    {
        auto document = scene_document::parse( text );
        if( !document )
        {
            return document.error();
        }
        return instantiate( document.value(), registry, components, parent );
    }
}
