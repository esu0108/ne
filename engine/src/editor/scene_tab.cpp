#include "scene_tab.h"

#include "ne/core/utf8.h"

#include <utility>

namespace ne::editor
{
    scene_tab::scene_tab( scene_tab_desc desc )
        : m_texts( desc.host.texts ),
          m_selected( desc.selected ),
          m_playing( desc.playing ? std::move( desc.playing ) : std::function<bool()>( [] { return false; } ) ),
          m_panels( std::move( desc.panels ) ),
          m_hierarchy( { .doc = desc.host.doc,
                         .input = desc.host.input,
                         .root = desc.host.root,
                         .content = desc.outline,
                         .texts = desc.host.texts,
                         .registry = desc.registry,
                         .components = desc.components,
                         .assets = desc.assets,
                         .clipboard = desc.host.clipboard } ),
          m_inspector( { .doc = desc.host.doc,
                         .input = desc.host.input,
                         .root = desc.host.root,
                         .content = desc.properties,
                         .texts = desc.host.texts,
                         .registry = desc.registry,
                         .components = desc.components,
                         .assets = desc.assets,
                         .clipboard = desc.host.clipboard } ),
          m_history( desc.registry, desc.components ),
          m_session( { .registry = desc.registry,
                       .components = desc.components,
                       .texts = desc.host.texts,
                       .history = m_history,
                       .file = std::move( desc.file ),
                       .clear_scene = std::move( desc.clear_scene ),
                       .wanted = desc.wanted } ),
          m_edits( *this )
    {
    }

    std::string scene_tab::title() const
    {
        return file().empty() ? std::string( m_texts( "panel.scene" ) ) : path_to_utf8( file().filename() );
    }

    std::string scene_tab::file_name() const
    {
        return m_texts.format( "document.scene", path_to_utf8( file().filename() ) );
    }

    void scene_tab::process( const editor_frame& frame )
    {
        m_hierarchy.process( frame );
        m_inspector.process( frame );
    }

    std::string scene_tab::operation_name( const undo_operation& operation ) const
    {
        switch( operation.kind )
        {
        case undo_kind::create: return std::string( m_texts( "undo.create" ) );
        case undo_kind::destroy: return std::string( m_texts( "undo.destroy" ) );
        case undo_kind::reparent: return std::string( m_texts( "undo.reparent" ) );
        case undo_kind::reorder: return std::string( m_texts( "undo.reorder" ) );
        case undo_kind::rename: return std::string( m_texts( "undo.rename" ) );
        case undo_kind::transform: return std::string( m_texts( "undo.transform" ) );
        case undo_kind::component: return m_texts.format( "undo.component", operation.component );
        case undo_kind::edit: break;
        }
        return std::string( m_texts( "undo.edit" ) );
    }

    std::string scene_tab::scene_edits::undo_name() const
    {
        const undo_operation* operation = can_undo() ? m_owner.m_history.next_undo() : nullptr;
        return operation ? m_owner.operation_name( *operation ) : std::string();
    }

    std::string scene_tab::scene_edits::redo_name() const
    {
        const undo_operation* operation = can_redo() ? m_owner.m_history.next_redo() : nullptr;
        return operation ? m_owner.operation_name( *operation ) : std::string();
    }

    void scene_tab::scene_edits::undo()
    {
        if( can_undo() )
        {
            m_owner.m_selected.select( m_owner.m_history.undo() );
        }
    }

    void scene_tab::scene_edits::redo()
    {
        if( can_redo() )
        {
            m_owner.m_selected.select( m_owner.m_history.redo() );
        }
    }
}
