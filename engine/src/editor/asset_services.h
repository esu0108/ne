#pragma once

// タブがアセットの一覧(アセットのパネル。元ファイル側の一覧で、変換を待たない)を使うためのインターフェース。アセットのパネルはタブの所有者より後に
// 作られるので、所有者(document_support)が持ち、エディタがつなぐ(つなぐまでは空: 書けず、引けない)。
// read_only_services() は asset_database から引くだけのもの(書けない。テストや、アセットのパネルの無いとき)。

#include "ne/asset/asset_database.h"

#include <algorithm>
#include <functional>
#include <string_view>
#include <vector>

namespace ne::editor
{
    struct asset_services
    {
        // 元ファイル(元のアセットのフォルダからの名前)に中身を書き、変換を頼む(アセットの操作。元に戻せる)。undo_name は操作の名前。
        // 書けたら true
        std::function<bool( std::string_view source, std::string_view contents, std::string_view undo_name )> write;
        std::function<const asset::asset_entry*( const guid& id )> find;                         // 無ければ null
        std::function<std::vector<const asset::asset_entry*>( std::string_view type )> list;   // その種類のもの(元ファイルの名前の順)

        const asset::asset_entry* find_or_null( const guid& id ) const { return find && id.valid() ? find( id ) : nullptr; }
        std::vector<const asset::asset_entry*> list_or_empty( std::string_view type ) const
        {
            return list ? list( type ) : std::vector<const asset::asset_entry*>{};
        }
    };

    // database から引くだけのもの(database はこれより長く生きる)
    inline asset_services read_only_services( const asset::asset_database& database )
    {
        return { .find = [ &database ]( const guid& id ) { return database.find( id ); },
                 .list = [ &database ]( std::string_view type ) {
                     std::vector<const asset::asset_entry*> out;
                     for( const asset::asset_entry* entry : database.entries() )
                     {
                         if( entry->type == type )
                         {
                             out.push_back( entry );
                         }
                     }
                     std::ranges::sort( out, []( const asset::asset_entry* a, const asset::asset_entry* b ) { return a->source < b->source; } );
                     return out;
                 } };
    }
}
