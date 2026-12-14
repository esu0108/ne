#include "document_manager.h"

#include "ne/core/log.h"
#include "ne/core/utf8.h"

#include <algorithm>
#include <format>
#include <optional>
#include <utility>

namespace ne::editor
{
    namespace
    {
        constexpr u32 button_save = 0;
        constexpr u32 button_discard = 1;
        constexpr u32 button_cancel = 2;
        constexpr float message_seconds = 3.0f;   // 保存の結果をステータスバーに出す長さ

        bool same_file( const std::filesystem::path& a, const std::filesystem::path& b )
        {
            return !a.empty() && a.lexically_normal() == b.lexically_normal();
        }
    }

    document_manager::document_manager( document_manager_desc desc )
        : m_dock( desc.dock ),
          m_doc( desc.doc ),
          m_input( desc.input ),
          m_root( desc.root ),
          m_texts( desc.texts ),
          m_dialog( desc.dialog ),
          m_clipboard( desc.clipboard ),
          m_home_panel( std::move( desc.home_panel ) ),
          m_workspace( std::move( desc.workspace ) )
    {
    }

    document_manager::~document_manager()
    {
        // 開いたものは、中身(タブの要素の子)を先に壊してからタブを消す
        while( m_entries.size() > 0 && m_entries.back().owned )
        {
            const std::string panel = m_entries.back().document->panels().front();
            m_entries.pop_back();
            m_dock.remove_panel( panel );
        }
    }

    document_host document_manager::host() const
    {
        return { .doc = m_doc,
                 .input = m_input,
                 .root = m_root,
                 .texts = m_texts,
                 .clipboard = m_clipboard,
                 .view = {} };
    }

    void document_manager::attach( editor_document& document, std::string_view workspace_name )
    {
        m_entries.push_back( { .document = &document, .workspace = std::string( workspace_name ) } );
        if( m_entries.size() == 1 )
        {
            activate( 0 );   // 最初の対象は選んだ状態で始める
        }
        else
        {
            document.set_active( false );
        }
    }

    void document_manager::add_kind( std::string_view asset_type, document_factory factory, document_placement placement, document_file_of file_of )
    {
        m_kinds.push_back( { .asset_type = std::string( asset_type ), .open = std::move( factory ), .placement = std::move( placement ), .file_of = std::move( file_of ) } );
    }

    std::string_view document_manager::workspace_of( std::string_view asset_type ) const noexcept
    {
        const auto k = std::ranges::find( m_kinds, asset_type, &kind::asset_type );
        return k == m_kinds.end() ? std::string_view() : std::string_view( k->placement.workspace );
    }

    bool document_manager::has_open( std::string_view asset_type ) const
    {
        return std::ranges::any_of( m_entries, [ & ]( const entry& e ) { return e.owned && e.asset_type == asset_type; } );
    }

    bool document_manager::can_open( std::string_view asset_type ) const
    {
        return std::ranges::any_of( m_kinds, [ & ]( const kind& k ) { return k.asset_type == asset_type; } );
    }

    editor_document* document_manager::find( const std::filesystem::path& file ) noexcept
    {
        for( const entry& e : m_entries )
        {
            if( same_file( e.document->file(), file ) )
            {
                return e.document;
            }
        }
        return nullptr;
    }

    std::string document_manager::panel_beside() const
    {
        if( const editor_document* current = active() )
        {
            for( const std::string& panel : current->panels() )
            {
                if( m_dock.visible( panel ) )
                {
                    return panel;
                }
            }
        }
        return m_home_panel;
    }

    result<editor_document*> document_manager::open( std::string_view asset_type, const std::filesystem::path& requested, std::string_view anchor )
    {
        const auto k = std::ranges::find( m_kinds, asset_type, &kind::asset_type );
        const std::filesystem::path file = k != m_kinds.end() && k->file_of && !requested.empty() ? k->file_of( requested ) : requested;
        editor_document* existing = find( file );
        if( file.empty() )   // ファイルの無いものは、種類ごとに 1 つ
        {
            for( const entry& e : m_entries )
            {
                if( e.owned && e.asset_type == asset_type && e.document->file().empty() )
                {
                    existing = e.document;
                }
            }
        }
        if( existing )
        {
            for( const std::string& panel : existing->panels() )
            {
                m_dock.show( panel );
            }
            activate( index_of( *existing ) );
            existing->reveal( requested, anchor );
            return existing;
        }
        if( k == m_kinds.end() )
        {
            return make_error( std::format( "開けない種類です: {}", asset_type ) );
        }
        const std::string panel = std::format( "{}{}", panel_prefix, m_next_panel++ );
        const ui::node content = m_dock.add_panel( panel, file.empty() ? std::string( asset_type ) : path_to_utf8( file.filename() ),
                                                   { .confirm_close = true, .saved = false } );
        document_host h = host();
        h.view = content;
        auto made = k->open( { .file = file, .panel = panel, .host = h } );
        if( !made || made.value() == nullptr )
        {
            m_dock.remove_panel( panel );
            ne::error failure = made ? make_error( std::format( "開けません: {}", path_to_utf8( file ) ) ) : made.error();
            log_error( "{}", failure.message );
            return failure;
        }
        // 同じ並びの見えているタブの隣、無ければ決めた所
        const document_placement& where = k->placement;
        const auto group_of = [ this ]( std::string_view type ) -> std::string_view {
            const auto found = std::ranges::find( m_kinds, type, &kind::asset_type );
            return found != m_kinds.end() && !found->placement.group.empty() ? std::string_view( found->placement.group ) : type;
        };
        std::string same;
        for( const entry& e : m_entries )
        {
            if( e.owned && group_of( e.asset_type ) == group_of( asset_type ) && m_dock.visible( e.document->panels().front() ) )
            {
                same = e.document->panels().front();
            }
        }
        const std::string beside = panel_beside();
        m_entries.push_back( { .document = made.value().get(),
                               .owned = std::move( made.value() ),
                               .asset_type = std::string( asset_type ),
                               .workspace = !where.workspace.empty() ? where.workspace : m_workspace } );
        editor_document& document = *m_entries.back().document;
        document.set_active( false );
        if( !same.empty() )
        {
            m_dock.show_beside( panel, same );
        }
        else if( !where.neighbor.empty() && m_dock.shown( where.neighbor ) )
        {
            ui::dock_layout layout = m_dock.layout();
            (void)layout.dock( panel, layout.group_of( where.neighbor ), where.side, where.share );
            m_dock.set_layout( std::move( layout ) );
        }
        else
        {
            m_dock.show_beside( panel, beside );
        }
        activate( m_entries.size() - 1 );
        refresh_titles();
        document.reveal( requested, anchor );
        return &document;
    }

    bool document_manager::any_modified() const
    {
        return std::ranges::any_of( m_entries, []( const entry& e ) { return e.document->modified(); } );
    }

    bool document_manager::modified_in( std::string_view workspace_name ) const
    {
        return std::ranges::any_of( m_entries, [ & ]( const entry& e ) { return e.workspace == workspace_name && e.document->modified(); } );
    }

    bool document_manager::in_workspace( const entry& e ) const { return e.workspace == m_workspace; }

    void document_manager::set_workspace( std::string_view workspace_name )
    {
        if( workspace_name == m_workspace )
        {
            return;
        }
        m_workspace = std::string( workspace_name );
        // 戻ってきたワークスペースで今見えているものは、新しく見えたことにしない(選ぶのは最後に選んだもの)
        for( entry& e : m_entries )
        {
            e.visible = in_workspace( e ) && std::ranges::any_of( e.document->panels(), [ this ]( const std::string& p ) { return m_dock.visible( p ); } );
        }
        activate( last_chosen() );
    }

    std::size_t document_manager::index_of( const editor_document& document ) const noexcept
    {
        for( std::size_t i = 0; i < m_entries.size(); ++i )
        {
            if( m_entries[ i ].document == &document )
            {
                return i;
            }
        }
        return m_entries.size();
    }

    void document_manager::activate( std::optional<std::size_t> index )
    {
        if( index == m_active )
        {
            return;
        }
        if( m_active )
        {
            m_entries[ *m_active ].document->history().commit();   // 選び替える前の変化は、その対象の操作に
            m_entries[ *m_active ].document->set_active( false );
        }
        m_active = index;
        if( m_active )
        {
            m_entries[ *m_active ].document->set_active( true );
            m_entries[ *m_active ].chosen = ++m_chosen;
        }
    }

    std::optional<std::size_t> document_manager::last_chosen() const
    {
        std::optional<std::size_t> last;
        for( std::size_t i = 0; i < m_entries.size(); ++i )
        {
            const entry& e = m_entries[ i ];
            if( in_workspace( e ) && e.chosen > 0 && ( !last || e.chosen > m_entries[ *last ].chosen ) )
            {
                last = i;
            }
        }
        return last;
    }

    // --- 毎フレーム ---

    void document_manager::process( const editor_frame& frame )
    {
        if( m_entries.empty() )
        {
            return;
        }
        handle_close_requests();
        choose_active( frame );
        refresh_titles();
        for( entry& e : m_entries )
        {
            e.document->process( frame );
            if( std::optional<document_link> link = e.document->take_link() )
            {
                m_links.push_back( std::move( *link ) );
            }
        }
        ask_question();
    }

    void document_manager::ask_question()
    {
        if( asking() || questioning() || m_dialog.is_open() )
        {
            return;   // 次のフレームに(問いは対象が持ったまま)
        }
        for( entry& e : m_entries )
        {
            if( std::optional<dialog_desc> question = e.document->take_question() )
            {
                m_questioner = e.document;
                m_question_cancel = question->cancel;
                m_dialog.open( std::move( *question ) );
                return;
            }
        }
    }

    void document_manager::cancel_question()
    {
        if( editor_document* questioner = std::exchange( m_questioner, nullptr ) )
        {
            m_dialog.close();
            questioner->answered( m_question_cancel );
        }
    }

    bool document_manager::typing() const
    {
        return std::ranges::any_of( m_entries, []( const entry& e ) { return e.document->typing(); } );
    }

    void document_manager::choose_active( const editor_frame& frame )
    {
        // パネルの中を押した対象
        std::optional<std::size_t> chosen;
        std::optional<glm::vec2> press;
        for( const platform::pointer_event& e : frame.raw.pointer_events )
        {
            if( e.down )
            {
                press = e.position;
                break;
            }
        }
        std::optional<std::size_t> first_visible;
        for( std::size_t i = 0; i < m_entries.size(); ++i )
        {
            entry& e = m_entries[ i ];
            if( !in_workspace( e ) )
            {
                e.visible = false;   // ほかのワークスペースのもの
                continue;
            }
            bool now_visible = false;
            for( const std::string& panel : e.document->panels() )
            {
                if( !m_dock.visible( panel ) )
                {
                    continue;
                }
                now_visible = true;
                if( press && m_dock.content_bounds( panel ).contains( *press ) )
                {
                    chosen = i;
                }
            }
            if( now_visible && !e.visible && !chosen )
            {
                chosen = i;   // 新しく見えた(タブを選んだ・開いた)
            }
            if( now_visible && !first_visible )
            {
                first_visible = i;
            }
            e.visible = now_visible;
        }
        if( chosen )
        {
            activate( *chosen );
        }
        else if( ( !m_active || !m_entries[ *m_active ].visible ) && first_visible )
        {
            activate( *first_visible );
        }
    }

    void document_manager::refresh_titles()
    {
        for( entry& e : m_entries )
        {
            if( !e.owned )
            {
                continue;
            }
            std::string shown = e.document->modified() ? "● " + e.document->title() : e.document->title();
            if( shown != e.shown_title )
            {
                e.shown_title = std::move( shown );
                m_dock.set_title( e.document->panels().front(), e.shown_title );
            }
        }
    }

    void document_manager::update( float delta_time, bool interacting )
    {
        m_message_time = std::max( m_message_time - delta_time, 0.0f );
        for( entry& e : m_entries )
        {
            e.document->update( delta_time );
            e.document->history().update( interacting || e.document->interacting() );
        }
    }

    // --- 保存 ---

    result<void> document_manager::save( editor_document& document )
    {
        auto written = write( document );
        show_message( written ? m_texts.format( "status.saved", document.file_name() )
                              : m_texts.format( "status.save_failed", document.file_name(), written.error().message ) );
        return written;
    }

    save_all_result document_manager::save_all()
    {
        save_all_result counts;
        for( entry& e : m_entries )
        {
            editor_document& document = *e.document;
            document.history().commit();   // 打っている途中の変更も
            document.check_modified();
            if( !document.modified() )
            {
                continue;
            }
            if( !document.can_save() )
            {
                ++counts.not_saved;
                continue;
            }
            if( write( document ) )
            {
                ++counts.saved;
            }
            else
            {
                ++counts.not_saved;
            }
        }
        // 件数を出す(失敗の理由はログに)
        if( counts.not_saved == 0 )
        {
            show_message( m_texts.format( "status.saved_all", counts.saved ) );
        }
        else
        {
            show_message( m_texts.format( "status.saved_all_partly", counts.saved, counts.not_saved ) );
        }
        return counts;
    }

    bool document_manager::can_save_all() const
    {
        return std::ranges::any_of( m_entries, []( const entry& e ) { return e.document->modified() && e.document->can_save(); } );
    }

    std::string document_manager::status() const
    {
        if( m_message_time > 0.0f )
        {
            return m_message;
        }
        const editor_document* current = active();
        return current != nullptr ? current->status() : std::string();
    }

    result<void> document_manager::write( editor_document& document )
    {
        document.history().commit();
        if( auto saved = document.save(); !saved )
        {
            log_error( "{} を保存できません: {}", path_to_utf8( document.file() ), saved.error().message );
            return saved;
        }
        log_info( "保存しました: {}", path_to_utf8( document.file() ) );
        return {};
    }

    void document_manager::show_message( std::string message )
    {
        m_message = std::move( message );
        m_message_time = message_seconds;
    }

    // --- 閉じる ---

    void document_manager::handle_close_requests()
    {
        for( const std::string& panel : m_dock.close_requests() )
        {
            for( entry& e : m_entries )
            {
                if( e.owned && e.document->panels().front() == panel )
                {
                    close( *e.document );
                    break;
                }
            }
        }
    }

    void document_manager::close( editor_document& document )
    {
        const std::size_t index = index_of( document );
        if( index >= m_entries.size() || !m_entries[ index ].owned || asking() )
        {
            return;
        }
        if( m_questioner == &document )
        {
            cancel_question();
        }
        document.history().commit();
        document.check_modified();
        if( !document.modified() )
        {
            remove( index );
            return;
        }
        m_closing = closing::tab;
        m_queue = { &document };
        ask_next();
    }

    void document_manager::files_moved( const std::filesystem::path& source_root, const asset_moves& moves )
    {
        for( entry& e : m_entries )
        {
            editor_document& document = *e.document;
            const std::string before = asset_path::of_file( source_root, document.file() );   // 置き場の外・ファイルの無いものは空
            document.references_moved( source_root, moves );                                 // file() はまだ前の名前
            if( const std::string after = asset_path::after( moves, before ); !before.empty() && after != before )
            {
                document.file_moved( source_root / utf8_to_path( after ) );   // タブの題は次のフレームに直る
            }
        }
    }

    void document_manager::assets_cooked( std::span<const asset::asset_entry> cooked )
    {
        for( entry& e : m_entries )
        {
            e.document->assets_cooked( cooked );
        }
    }

    void document_manager::assets_cook_failed( std::span<const cook_failure> failed )
    {
        for( entry& e : m_entries )
        {
            e.document->assets_cook_failed( failed );
        }
    }

    void document_manager::submit_views( app::frame_context& frame )
    {
        for( entry& e : m_entries )
        {
            const auto panel_names = e.document->panels();
            e.document->submit_views( frame, std::ranges::any_of( panel_names, [ this ]( const std::string& p ) { return m_dock.visible( p ); } ) );
        }
    }

    bool document_manager::discard( editor_document& document )
    {
        const std::size_t index = index_of( document );
        if( index >= m_entries.size() || !m_entries[ index ].owned )
        {
            return false;
        }
        if( asking() && std::ranges::find( m_queue, &document ) != m_queue.end() )
        {
            return false;   // 保存するか聞いている
        }
        remove( index );
        return true;
    }

    bool document_manager::request_close()
    {
        if( m_allowed )
        {
            return true;
        }
        if( asking() )
        {
            return false;   // 聞いている途中
        }
        cancel_question();
        m_queue.clear();
        for( entry& e : m_entries )
        {
            e.document->history().commit();
            e.document->check_modified();
            if( e.document->modified() && e.document->can_save() )
            {
                m_queue.push_back( e.document );
            }
        }
        if( m_queue.empty() )
        {
            m_allowed = true;
            return true;
        }
        m_closing = closing::window;
        ask_next();
        return false;
    }

    void document_manager::ask_next()
    {
        editor_document& document = *m_queue.front();
        activate( index_of( document ) );
        m_dialog.open( { .title = std::string( m_texts( "dialog.save_title" ) ),
                         .message = m_texts.format( "dialog.save_message", document.file_name() ),
                         .buttons = { std::string( m_texts( "dialog.save" ) ), std::string( m_texts( "dialog.discard" ) ),
                                      std::string( m_texts( "dialog.cancel" ) ) },
                         .accept = button_save,
                         .cancel = button_cancel } );
    }

    bool document_manager::answer( u32 button )
    {
        if( editor_document* questioner = std::exchange( m_questioner, nullptr ) )
        {
            questioner->answered( button );
            return false;
        }
        if( !asking() || m_queue.empty() )
        {
            return false;
        }
        if( button != button_save && button != button_discard )
        {
            m_closing = closing::none;   // キャンセル: 閉じない
            m_queue.clear();
            return false;
        }
        editor_document& document = *m_queue.front();
        if( button == button_save )
        {
            if( auto saved = save( document ); !saved )
            {
                ask_next();   // 保存できなかった: もう一度選ばせる
                m_dialog.set_error( saved.error().message );
                return false;
            }
        }
        m_queue.erase( m_queue.begin() );
        if( m_closing == closing::tab )
        {
            m_closing = closing::none;
            remove( index_of( document ) );
            return false;
        }
        if( !m_queue.empty() )
        {
            ask_next();
            return false;
        }
        m_closing = closing::none;
        m_allowed = true;
        return true;
    }

    void document_manager::remove( std::size_t index )
    {
        if( index >= m_entries.size() || !m_entries[ index ].owned )
        {
            return;
        }
        if( m_questioner == m_entries[ index ].document )
        {
            m_questioner = nullptr;   // 答えを渡す先が無くなる
            m_dialog.close();
        }
        const std::string panel = m_entries[ index ].document->panels().front();
        const bool was_active = index == m_active;
        if( was_active )
        {
            m_entries[ index ].document->set_active( false );
        }
        m_entries.erase( m_entries.begin() + static_cast<std::ptrdiff_t>( index ) );   // 中身を先に壊す
        m_dock.remove_panel( panel );
        if( was_active )
        {
            m_active.reset();   // 選び直す(activate() が前のものを触らないように)。同じワークスペースの見えているもの、
            std::optional<std::size_t> next = last_chosen();   // 無ければ最後に選んだもの
            for( std::size_t i = 0; i < m_entries.size(); ++i )
            {
                if( m_entries[ i ].visible && in_workspace( m_entries[ i ] ) )
                {
                    next = i;
                    break;
                }
            }
            activate( next );
        }
        else if( m_active && index < *m_active )
        {
            --*m_active;
        }
    }
}
