#include "ne/ui/markup_widgets.h"

#include "ne/core/log.h"
#include "ne/ui/markup.h"

#include <charconv>
#include <format>
#include <optional>
#include <utility>

namespace ne::ui
{
    namespace
    {
        constexpr u32 no_choice = ~0u;

        std::optional<double> parse_number( std::string_view s ) noexcept
        {
            double out = 0.0;
            const auto [ end, error ] = std::from_chars( s.data(), s.data() + s.size(), out );
            return error == std::errc() && end == s.data() + s.size() ? std::optional( out ) : std::nullopt;
        }

        u32 index_of( const std::vector<widget_option>& options, std::string_view value ) noexcept
        {
            const auto it = std::ranges::find( options, value, &widget_option::value );
            return it != options.end() ? static_cast<u32>( it - options.begin() ) : no_choice;
        }

        u32 index_of( const std::vector<widget_option>& options, double number ) noexcept
        {
            const auto it = std::ranges::find_if( options, [ & ]( const widget_option& o ) { return parse_number( o.value ) == number; } );
            return it != options.end() ? static_cast<u32>( it - options.begin() ) : no_choice;
        }

        // 選ぶウィジェット(dropdown・radio_group・tabs)
        template <class Holder>
        std::optional<u32> selected_of( const Holder& holder )
        {
            return std::visit(
                []( [[maybe_unused]] const auto& w ) -> std::optional<u32> {
                    if constexpr( requires { w->selected(); } )
                    {
                        return w->selected();
                    }
                    else
                    {
                        return std::nullopt;
                    }
                },
                holder );
        }

        template <class Holder>
        void select( const Holder& holder, u32 index )
        {
            std::visit(
                [ & ]( [[maybe_unused]] const auto& w ) {
                    if constexpr( requires { w->set_selected( index ); } )
                    {
                        w->set_selected( index );
                    }
                },
                holder );
        }

        // variable に next を書く。変わったら true
        template <class T>
        bool write( T& variable, const T& next )
        {
            const bool differs = variable != next;
            variable = next;
            return differs;
        }

        bool is_whole( const std::optional<double>& step ) noexcept
        {
            return step && *step >= 1.0 && *step == std::floor( *step );
        }
    }

    markup_widgets::markup_widgets( document& doc, interaction& input, ui_root& popups, const markup_widgets_options& options )
        : m_doc( doc ), m_input( input ), m_popups( popups ), m_options( options )
    {
    }

    markup_widgets::~markup_widgets() = default;

    // --- 作る ---

    node markup_widgets::create( const markup& file, const markup_element& e, node parent, std::vector<node>& parts )
    {
        const markup_widget& w = e.widget;
        entry made;
        std::vector<std::string> labels;
        std::vector<std::size_t> places;   // options の番号 → e.children の番号
        for( std::size_t i = 0; i < e.children.size(); ++i )
        {
            const markup_element& child = file.elements()[ e.children[ i ] ];
            if( child.kind == markup_kind::option || child.kind == markup_kind::page )
            {
                labels.push_back( child.kind == markup_kind::page ? child.label : child.text );
                made.options.push_back( { .value = child.value.value_or( std::string() ), .label = labels.back() } );
                places.push_back( i );
            }
        }
        parts.assign( e.children.size(), node{} );
        switch( w.type )
        {
        case widget_type::checkbox: made.widget = std::make_unique<checkbox>( m_doc, m_input, parent, e.text ); break;
        case widget_type::slider:
        {
            slider_options o;
            o.min = w.min.value_or( o.min );
            o.max = w.max.value_or( std::max( o.max, o.min ) );
            o.step = w.step.value_or( o.step );
            o.key_step = w.key_step.value_or( o.key_step );
            made.widget = std::make_unique<slider>( m_doc, m_input, parent, o );
            made.whole = is_whole( w.step );
            break;
        }
        case widget_type::number_field:
        {
            number_field_options o;
            o.min = w.min.value_or( o.min );
            o.max = w.max.value_or( o.max );
            o.step = w.step.value_or( o.step );
            o.key_step = w.key_step.value_or( o.key_step );
            o.decimals = w.decimals.value_or( o.decimals );
            o.integer = w.integer;
            o.label = e.label;
            o.board = m_options.board;
            made.widget = std::make_unique<number_field>( m_doc, m_input, parent, o );
            made.whole = w.integer;
            break;
        }
        case widget_type::text_field:
        {
            text_field_options o;
            o.multiline = w.multiline;
            o.max_length = w.max_length;
            o.placeholder = w.placeholder;
            o.board = m_options.board;
            made.widget = std::make_unique<text_field>( m_doc, m_input, parent, o );
            break;
        }
        case widget_type::progress_bar: made.widget = std::make_unique<progress_bar>( m_doc, parent ); break;
        case widget_type::dropdown: made.widget = std::make_unique<dropdown>( m_doc, m_input, m_popups, parent, shown_labels( made.options ) ); break;
        case widget_type::radio_group:
        {
            auto group = std::make_unique<radio_group>( m_doc, m_input, parent, labels );
            for( std::size_t i = 0; i < places.size(); ++i )
            {
                parts[ places[ i ] ] = group->item( static_cast<u32>( i ) );
            }
            made.widget = std::move( group );
            break;
        }
        case widget_type::tabs:
        {
            auto pages = std::make_unique<tabs>( m_doc, m_input, parent, labels );
            for( std::size_t i = 0; i < places.size(); ++i )
            {
                parts[ places[ i ] ] = pages->page( static_cast<u32>( i ) );
            }
            made.widget = std::move( pages );
            break;
        }
        }
        made.box = std::visit( []( const auto& held ) { return held->box(); }, made.widget );
        set_first_value( made, e );
        return m_entries.emplace_back( std::move( made ) ).box;
    }

    void markup_widgets::set_first_value( entry& made, const markup_element& e )
    {
        const std::optional<double> number = e.value ? parse_number( *e.value ) : std::nullopt;
        if( const auto* flag = std::get_if<std::unique_ptr<checkbox>>( &made.widget ) )
        {
            ( *flag )->set_checked( e.value == "true" );
        }
        else if( const auto* range = std::get_if<std::unique_ptr<slider>>( &made.widget ); range != nullptr && number )
        {
            ( *range )->set_value( *number );
        }
        else if( const auto* field = std::get_if<std::unique_ptr<number_field>>( &made.widget ) )
        {
            constexpr double infinity = std::numeric_limits<double>::infinity();
            ( *field )->set_value( std::clamp( number.value_or( 0.0 ), e.widget.min.value_or( -infinity ), e.widget.max.value_or( infinity ) ) );
        }
        else if( const auto* bar = std::get_if<std::unique_ptr<progress_bar>>( &made.widget ); bar != nullptr && number )
        {
            ( *bar )->set_value( static_cast<float>( *number ) );
        }
        else if( const auto* input = std::get_if<std::unique_ptr<text_field>>( &made.widget ); input != nullptr && e.value )
        {
            ( *input )->set_text( *e.value );
        }
        else if( e.value )
        {
            select( made.widget, index_of( made.options, std::string_view( *e.value ) ) );
        }
    }

    // --- 毎フレーム ---

    void markup_widgets::process()
    {
        std::erase_if( m_entries, [ this ]( const entry& e ) { return !m_doc.alive( e.box ); } );
        refresh_texts();
        for( entry& e : m_entries )
        {
            std::visit(
                [ & ]( [[maybe_unused]] const auto& w ) {
                    if constexpr( requires { w->process(); } )
                    {
                        w->process();
                        e.changed |= w->changed();
                    }
                },
                e.widget );
        }
    }

    void markup_widgets::clear()
    {
        m_entries.clear();
        m_reported.clear();
    }

    // --- 値 ---

    markup_widgets::entry* markup_widgets::entry_of( node n ) noexcept
    {
        const auto it = std::ranges::find( m_entries, n, &entry::box );
        return m_doc.alive( n ) && it != m_entries.end() ? &*it : nullptr;
    }

    const markup_widgets::entry* markup_widgets::entry_of( node n ) const noexcept
    {
        const auto it = std::ranges::find( m_entries, n, &entry::box );
        return m_doc.alive( n ) && it != m_entries.end() ? &*it : nullptr;
    }

    void markup_widgets::report( node n, std::string_view name, std::string_view why )
    {
        const std::string target = name.empty() ? std::format( "要素 {}", n.index ) : std::format( "\"{}\"", name );
        if( const std::string message = std::format( "{}: {}", target, why ); m_reported.insert( message ).second )
        {
            log_warning( "UI のウィジェット {}", message );
        }
    }

    markup_widgets::entry* markup_widgets::require( node n, std::string_view name )
    {
        entry* e = entry_of( n );
        if( e == nullptr )
        {
            report( n, name, n.valid() ? "この要素はウィジェットではありません" : "この id の要素がありません" );
        }
        return e;
    }

    bool markup_widgets::mismatch( node n, std::string_view name, std::string_view variable )
    {
        report( n, name, std::format( "このウィジェットに{}の変数はつなげません", variable ) );
        return false;
    }

    bool markup_widgets::edit_flag( node n, bool& value, std::string_view name )
    {
        entry* e = require( n, name );
        if( e == nullptr )
        {
            return false;
        }
        const auto* flag = std::get_if<std::unique_ptr<checkbox>>( &e->widget );
        if( flag == nullptr )
        {
            return mismatch( n, name, "bool " );
        }
        if( !std::exchange( e->changed, false ) )
        {
            ( *flag )->set_checked( value );
            return false;
        }
        return write( value, ( *flag )->checked() );
    }

    bool markup_widgets::edit_text( node n, std::string& value, std::string_view name )
    {
        entry* e = require( n, name );
        if( e == nullptr )
        {
            return false;
        }
        if( const auto* field = std::get_if<std::unique_ptr<text_field>>( &e->widget ) )
        {
            if( std::exchange( e->changed, false ) )
            {
                return write( value, ( *field )->text() );
            }
            if( ( *field )->text() != value )   // 同じなら、キャレットと元に戻す履歴を残す
            {
                ( *field )->set_text( value );
            }
            return false;
        }
        const std::optional<u32> selected = selected_of( e->widget );
        if( !selected )
        {
            return mismatch( n, name, "文字列" );
        }
        if( std::exchange( e->changed, false ) && *selected < e->options.size() )
        {
            return write( value, e->options[ *selected ].value );
        }
        select( e->widget, index_of( e->options, std::string_view( value ) ) );
        return false;
    }

    bool markup_widgets::edit_number( node n, double& value, bool whole, std::string_view name )
    {
        entry* e = require( n, name );
        if( e == nullptr )
        {
            return false;
        }
        if( const auto* bar = std::get_if<std::unique_ptr<progress_bar>>( &e->widget ) )
        {
            ( *bar )->set_value( static_cast<float>( value ) );
            return false;
        }
        const auto follow = [ & ]( const auto& widget ) {
            if( whole && !e->whole )
            {
                report( n, name, "整数の変数につなぐときは、slider なら step に整数を、number-field なら integer を書きます" );
            }
            if( std::exchange( e->changed, false ) )
            {
                value = widget->value();
                return true;
            }
            widget->set_value( value );
            return false;
        };
        if( const auto* range = std::get_if<std::unique_ptr<slider>>( &e->widget ) )
        {
            return follow( *range );
        }
        if( const auto* field = std::get_if<std::unique_ptr<number_field>>( &e->widget ) )
        {
            return follow( *field );
        }
        const std::optional<u32> selected = selected_of( e->widget );
        if( !selected )
        {
            return mismatch( n, name, "数" );
        }
        if( std::exchange( e->changed, false ) && *selected < e->options.size() )
        {
            if( const std::optional<double> number = parse_number( e->options[ *selected ].value ) )
            {
                value = *number;
                return true;
            }
            report( n, name, std::format( "value \"{}\" は数ではないので、文字列の変数につなぎます", e->options[ *selected ].value ) );
        }
        select( e->widget, index_of( e->options, value ) );
        return false;
    }

    void markup_widgets::set_enabled( node n, bool on )
    {
        entry* e = require( n, {} );
        if( e == nullptr )
        {
            return;
        }
        std::visit(
            [ & ]( [[maybe_unused]] const auto& w ) {
                if constexpr( requires { w->set_enabled( on ); } )
                {
                    w->set_enabled( on );
                }
                else   // progress_bar
                {
                    m_doc.set_enabled( n, on );
                }
            },
            e->widget );
    }

    void markup_widgets::set_options( node n, std::vector<widget_option> options )
    {
        entry* e = require( n, {} );
        if( e == nullptr )
        {
            return;
        }
        const auto* choices = std::get_if<std::unique_ptr<dropdown>>( &e->widget );
        if( choices == nullptr )
        {
            report( n, {}, "選択肢を替えられるのは dropdown だけです" );
            return;
        }
        e->options = std::move( options );
        e->changed = false;
        ( *choices )->set_items( shown_labels( e->options ) );
    }

    std::vector<std::string> markup_widgets::shown_labels( const std::vector<widget_option>& options ) const
    {
        std::vector<std::string> out;
        for( const widget_option& o : options )
        {
            out.push_back( m_options.texts != nullptr ? localized_text( *m_options.texts, o.label ) : o.label );
        }
        return out;
    }

    void markup_widgets::refresh_texts()
    {
        if( m_options.texts == nullptr || m_options.texts->version() == m_texts_version )
        {
            return;
        }
        m_texts_version = m_options.texts->version();
        for( const entry& e : m_entries )
        {
            if( const auto* choices = std::get_if<std::unique_ptr<dropdown>>( &e.widget ) )
            {
                ( *choices )->set_items( shown_labels( e.options ) );
            }
        }
    }
}
