#include "editor_menu.h"

#include <string>
#include <utility>

namespace ne::editor
{
    std::vector<ui::menu_bar_item> build_editor_menu( const editor_menu_state& state, const text_catalog& texts, std::vector<editor_action>& actions )
    {
        using enum editor_command;
        actions.clear();
        const auto id_of = [ & ]( editor_action a ) {
            actions.push_back( std::move( a ) );
            return static_cast<u32>( actions.size() );   // 0 は使わない
        };
        const auto item = [ & ]( editor_action a, std::string_view label_key, std::string_view shortcut = {}, bool enabled = true ) {
            return ui::menu_item::action( id_of( std::move( a ) ), std::string( texts( label_key ) ), std::string( shortcut ), enabled );
        };
        // できる操作の名前(無ければ既定のテキストで、使えない)
        const auto history = [ & ]( editor_action a, std::string_view label, std::string_view fallback_key, std::string_view shortcut ) {
            return ui::menu_item::action( id_of( std::move( a ) ), label.empty() ? std::string( texts( fallback_key ) ) : std::string( label ),
                                          std::string( shortcut ), !label.empty() );
        };

        std::vector<ui::menu_item> view;
        for( const editor_menu_state::workspace& w : state.workspaces )
        {
            const std::string target( w.info->id );
            std::vector<ui::menu_item> items;
            for( std::size_t i = 0; i < w.info->panels.size(); ++i )
            {
                const std::string_view panel = w.info->panels[ i ];
                const u32 id = id_of( { .command = toggle_panel, .panel = std::string( panel ), .workspace = target } );
                items.push_back( ui::menu_item::check( id, std::string( texts( panel_title( panel ) ) ), i < w.shown.size() && w.shown[ i ] ) );
            }
            items.push_back( ui::menu_item::divider() );
            items.push_back( item( { .command = reset_layout, .workspace = target }, "menu.reset_layout" ) );
            view.push_back( ui::menu_item::submenu( std::string( texts( w.info->title ) ), std::move( items ) ) );
        }
        view.push_back( ui::menu_item::divider() );
        view.push_back( item( { .command = frame_selected }, "menu.frame_selected", "F", state.has_selection ) );

        const bool selected = state.has_selection;
        std::vector<ui::menu_bar_item> menus = { { .label = std::string( texts( "menu.file" ) ),
                   .items = { ui::menu_item::action( id_of( { .command = save_document } ),
                                                     state.file.save_target.empty() ? std::string( texts( "menu.save" ) )
                                                                                    : texts.format( "menu.save_named", state.file.save_target ),
                                                     "Ctrl+S", state.file.save ),
                              item( { .command = save_all_documents }, "menu.save_all", "Ctrl+Shift+S", state.file.save_all ),
                              item( { .command = revert_document }, "menu.revert", {}, state.file.revert ),
                              ui::menu_item::divider(),
                              item( { .command = quit }, "menu.exit", "Alt+F4" ) } },
                 { .label = std::string( texts( "menu.edit" ) ),
                   .items = { history( { .command = undo }, state.undo, "menu.undo", "Ctrl+Z" ),
                              history( { .command = redo }, state.redo, "menu.redo", "Ctrl+Y" ),
                              ui::menu_item::divider(),
                              item( { .command = cut }, "menu.cut", "Ctrl+X", selected ),
                              item( { .command = copy }, "menu.copy", "Ctrl+C", selected ),
                              item( { .command = paste }, "menu.paste", "Ctrl+V" ),
                              item( { .command = paste_as_child }, "menu.paste_child", "Ctrl+Shift+V", selected ),
                              ui::menu_item::divider(),
                              item( { .command = duplicate }, "menu.duplicate", "Ctrl+D", selected ),
                              item( { .command = delete_selection }, "menu.delete", "Delete", selected ) } },
                 { .label = std::string( texts( "menu.view" ) ), .items = std::move( view ) } };
        if( const navigation_commands& navigation = state.navigation; navigation.available )
        {
            menus.push_back( { .label = std::string( texts( "menu.navigation" ) ),
                               .items = { item( { .command = bake_nav_mesh }, "menu.nav_bake", {}, navigation.bake ),
                                          ui::menu_item::divider(),
                                          ui::menu_item::check( id_of( { .command = toggle_nav_mesh } ), std::string( texts( "menu.nav_show" ) ), navigation.shown ),
                                          ui::menu_item::check( id_of( { .command = toggle_nav_agents } ), std::string( texts( "menu.nav_agents" ) ), navigation.agents ),
                                          ui::menu_item::check( id_of( { .command = toggle_nav_path } ), std::string( texts( "menu.nav_path" ) ), navigation.path ) } } );
        }
        if( const lighting_commands& lighting = state.lighting; lighting.lightmaps || lighting.environments )
        {
            std::vector<ui::menu_item> items;
            if( lighting.lightmaps )
            {
                items.push_back( item( { .command = bake_lightmaps }, "menu.lightmap_bake", {}, lighting.bake ) );
                items.push_back( item( { .command = cancel_lightmaps }, "menu.lightmap_cancel", {}, lighting.cancel ) );
            }
            if( lighting.environments )
            {
                if( !items.empty() )
                {
                    items.push_back( ui::menu_item::divider() );
                }
                items.push_back( item( { .command = capture_environments }, "menu.environment_capture", {}, lighting.capture ) );
            }
            menus.push_back( { .label = std::string( texts( "menu.lighting" ) ), .items = std::move( items ) } );
        }
        return menus;
    }
}
