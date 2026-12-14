#include "inspector_fields.h"

#include "ne/core/utf8.h"
#include "ne/render/gpu_mesh.h"
#include "ne/render/material_assets.h"
#include "ne/scene/component_registry.h"
#include "ne/scene/components.h"
#include "ne/scene/scene_file.h"

#include "asset_icons.h"
#include "asset_slot.h"
#include "editor_theme.h"
#include "inspector_field_parts.h"
#include "entity_label.h"
#include "panel_helpers.h"
#include "shared_style_sheet.h"

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

namespace ne::editor
{
    namespace field_detail
    {
        double read_number( const reflect::type_info& type, const void* value )
        {
            switch( type.kind )
            {
            case reflect::kind::signed_integer: return static_cast<double>( reflect::read_signed( type, value ) );
            case reflect::kind::unsigned_integer: return static_cast<double>( reflect::read_unsigned( type, value ) );
            default: return reflect::read_floating( type, value );
            }
        }

        void write_number( const reflect::type_info& type, void* value, double v )
        {
            switch( type.kind )
            {
            case reflect::kind::signed_integer: reflect::write_signed( type, value, static_cast<i64>( std::llround( v ) ) ); break;
            case reflect::kind::unsigned_integer: reflect::write_unsigned( type, value, static_cast<u64>( std::max( 0.0, std::round( v ) ) ) ); break;
            default: reflect::write_floating( type, value, v ); break;
            }
        }

        void set_text_if_changed( ui::document& doc, ui::node n, std::string_view text )
        {
            if( doc.text( n ) != text )
            {
                doc.set_text( n, text );
            }
        }

    }

    namespace
    {
        using reflect::kind;
        using reflect::type_info;
        using field_detail::read_number;
        using field_detail::write_number;
        using field_detail::set_text_if_changed;

        // 整数の型の範囲
        std::pair<double, double> integer_range( const type_info& type )
        {
            const u32 bits = type.size * 8;
            if( type.kind == kind::signed_integer )
            {
                const double half = std::ldexp( 1.0, static_cast<int>( bits ) - 1 );
                return { -half, half - 1.0 };
            }
            return { 0.0, std::ldexp( 1.0, static_cast<int>( bits ) ) - 1.0 };
        }

        // --- 1 つの値 ---

        class bool_editor final : public field_editor
        {
        public:
            bool_editor( const field_services& s, ui::node parent ) : field_editor( s.doc ), m_s( s ), m_check( s.doc, s.input, parent ) {}
            void show( const void* value ) override { m_check.set_checked( reflect::read_bool( value ) ); }
            bool apply( void* value, field_frame& ) override
            {
                m_check.process();
                if( !m_check.changed() )
                {
                    return false;
                }
                reflect::write_bool( value, m_check.checked() );
                return true;
            }
            ui::node box() const noexcept override { return m_check.box(); }

        private:
            field_services m_s;
            ui::checkbox m_check;
        };

        // 数のフィールドが並ぶもの(整数・小数・vec・quat)
        class numbers_editor : public field_editor
        {
        public:
            bool typing() const noexcept override
            {
                return std::ranges::any_of( m_fields, []( const std::unique_ptr<ui::number_field>& f ) { return f->editing(); } );
            }
            bool interacting() const noexcept override
            {
                return std::ranges::any_of( m_fields, []( const std::unique_ptr<ui::number_field>& f ) { return f->editing() || f->dragging(); } );
            }
            ui::node box() const noexcept override { return m_fields.front()->box(); }

        protected:
            explicit numbers_editor( const field_services& s ) : field_editor( s.doc ), m_s( s ) {}

            void add( ui::node parent, ui::number_field_options options, std::string_view extra_class = {} )
            {
                options.board = m_s.clipboard;
                m_fields.push_back( std::make_unique<ui::number_field>( m_s.doc, m_s.input, parent, options, grow_layout() ) );
                if( !extra_class.empty() )
                {
                    m_s.doc.add_class( m_fields.back()->box(), extra_class );
                }
            }
            void show_field( std::size_t i, double v )
            {
                if( !m_fields[ i ]->editing() )
                {
                    m_fields[ i ]->set_value( v );
                }
            }
            // 変わったフィールドごとに changed( 番号, 値 )。どれか変われば true
            template <class F>
            bool process( F&& changed )
            {
                bool any = false;
                for( std::size_t i = 0; i < m_fields.size(); ++i )
                {
                    m_fields[ i ]->process();
                    if( m_fields[ i ]->changed() )
                    {
                        changed( i, m_fields[ i ]->value() );
                        any = true;
                    }
                }
                return any;
            }

            field_services m_s;
            std::vector<std::unique_ptr<ui::number_field>> m_fields;
        };

        class scalar_editor final : public numbers_editor
        {
        public:
            scalar_editor( const field_services& s, ui::node parent, const type_info& type ) : numbers_editor( s ), m_type( type )
            {
                ui::number_field_options options;
                if( type.kind != kind::floating )
                {
                    options.integer = true;
                    options.step = 0.1;
                    std::tie( options.min, options.max ) = integer_range( type );
                }
                add( parent, options );
            }
            void show( const void* value ) override { show_field( 0, read_number( m_type, value ) ); }
            bool apply( void* value, field_frame& ) override
            {
                return process( [ & ]( std::size_t, double v ) { write_number( m_type, value, v ); } );
            }

        private:
            const type_info& m_type;
        };

        constexpr std::string_view axis_names[] = { "X", "Y", "Z", "W" };
        constexpr std::string_view axis_classes[] = { "insp-axis-x", "insp-axis-y", "insp-axis-z", "insp-axis-w" };

        class vector_editor final : public numbers_editor
        {
        public:
            vector_editor( const field_services& s, ui::node parent, const type_info& type ) : numbers_editor( s )
            {
                for( u32 i = 0; i < type.components; ++i )
                {
                    add( parent, { .step = 0.01, .label = std::string( axis_names[ i ] ) }, axis_classes[ i ] );
                }
            }
            void show( const void* value ) override
            {
                const float* values = static_cast<const float*>( value );
                for( std::size_t i = 0; i < m_fields.size(); ++i )
                {
                    show_field( i, values[ i ] );
                }
            }
            bool apply( void* value, field_frame& ) override
            {
                float* values = static_cast<float*>( value );
                return process( [ & ]( std::size_t i, double v ) { values[ i ] = static_cast<float>( v ); } );
            }
        };

        // オイラー角(度)。外で変わったときだけ求め直す(直している間に角度が飛ばないように)
        class rotation_editor final : public numbers_editor
        {
        public:
            rotation_editor( const field_services& s, ui::node parent ) : numbers_editor( s )
            {
                for( u32 i = 0; i < 3; ++i )
                {
                    add( parent, { .step = 0.5, .label = std::string( axis_names[ i ] ) }, axis_classes[ i ] );
                }
            }
            void show( const void* value ) override
            {
                const glm::quat& q = *static_cast<const glm::quat*>( value );
                if( q != m_shown )
                {
                    m_shown = q;
                    m_euler = glm::degrees( glm::eulerAngles( q ) );
                }
                for( std::size_t i = 0; i < 3; ++i )
                {
                    show_field( i, m_euler[ static_cast<int>( i ) ] );
                }
            }
            bool apply( void* value, field_frame& ) override
            {
                glm::quat& q = *static_cast<glm::quat*>( value );
                return process( [ & ]( std::size_t i, double v ) {
                    m_euler[ static_cast<int>( i ) ] = static_cast<float>( v );
                    q = glm::quat( glm::radians( m_euler ) );
                    m_shown = q;
                } );
            }

        private:
            glm::vec3 m_euler = glm::vec3( 0.0f );
            glm::quat m_shown = glm::quat( 1.0f, 0.0f, 0.0f, 0.0f );
        };

        class string_editor final : public field_editor
        {
        public:
            string_editor( const field_services& s, ui::node parent ) : field_editor( s.doc ), m_s( s )
            {
                ui::layout_style layout = grow_layout();
                layout.height = ui::length::px( 22.0f );
                m_field = std::make_unique<ui::text_field>( s.doc, s.input, parent, editor_field_options( 12.0f, s.clipboard ), layout );
                s.doc.add_class( m_field->box(), "insp-field" );
            }
            void show( const void* value ) override
            {
                const std::string& text = *static_cast<const std::string*>( value );
                if( !m_field->focused() && m_field->text() != text )
                {
                    m_field->set_text( text );
                }
            }
            bool apply( void* value, field_frame& ) override
            {
                m_field->process();
                if( !m_field->changed() )
                {
                    return false;
                }
                *static_cast<std::string*>( value ) = m_field->text();
                return true;
            }
            bool typing() const noexcept override { return m_field->focused(); }
            ui::node box() const noexcept override { return m_field->box(); }

        private:
            field_services m_s;
            std::unique_ptr<ui::text_field> m_field;
        };

        // --- ウィジェットの見た目(field_editor_sheet()) ---

        constexpr std::string_view field_style = R"nss(
.insp-field { padding: 0 6px; border-radius: 4px; background: $field; border: 1px $border; }
.insp-field:focus { border-color: $accent; }
.insp-hidden { display: none; }
.insp-readonly { font-size: 12px; color: $text-muted; white-space: nowrap; }
.insp-axis-x .ne-number-label { color: $axis-x; }
.insp-axis-y .ne-number-label { color: $axis-y; }
.insp-axis-z .ne-number-label { color: $axis-z; }
.insp-ref { height: 22px; padding: 0 6px; gap: 5px; border-radius: 4px; background: $field; border: 1px $border; cursor: pointer; }
.insp-ref:hover { border-color: #3a404c; }
.insp-ref.insp-drop-ok { border-color: #4c8dff88; }
.insp-ref.insp-drop-hover { border-color: $accent; background: #4c8dff26; }
.insp-ref-icon { width: 12px; height: 12px; color: $text-muted; }
.insp-ref-text { font-size: 12px; color: $text-field; white-space: nowrap; }
.insp-ref-empty .insp-ref-text { color: $text-faint; }
.insp-slot-index { min-width: 14px; max-width: 96px; font-size: 11px; color: $text-faint; }
.insp-mini { width: 20px; height: 20px; border-radius: 4px; justify-content: center; cursor: pointer; }
.insp-mini:hover { background: $hover; }
.insp-mini-icon { width: 11px; height: 11px; color: $text-label; }
)nss";

        // ドロップダウンで選ぶもの(列挙型・variant の選択肢)
        class choice_editor : public field_editor
        {
        public:
            ui::node box() const noexcept override { return m_choice.box(); }
            ui::dropdown* dropdown() noexcept override { return &m_choice; }
            ui::context_menu* menu() noexcept override { return &m_choice.menu(); }

        protected:
            choice_editor( const field_services& s, ui::node parent, std::vector<std::string> names )
                : field_editor( s.doc ), m_s( s ), m_choice( s.doc, s.input, s.root, parent, std::move( names ), grow_layout() )
            {
            }
            // 人が選び直したら番号
            std::optional<u32> chosen()
            {
                m_choice.process();
                return m_choice.changed() ? std::optional<u32>( m_choice.selected() ) : std::nullopt;
            }

            field_services m_s;
            ui::dropdown m_choice;
        };

        std::vector<std::string> enumerator_names( const type_info& type )
        {
            std::vector<std::string> names;
            for( const reflect::enumerator& e : type.enumerators )
            {
                names.emplace_back( e.name );
            }
            return names;
        }

        std::vector<std::string> alternative_names( const type_info& type )
        {
            std::vector<std::string> names;
            for( const type_info* alternative : type.alternatives )
            {
                names.push_back( alternative->name );
            }
            return names;
        }

        class enum_editor final : public choice_editor
        {
        public:
            enum_editor( const field_services& s, ui::node parent, const type_info& type ) : choice_editor( s, parent, enumerator_names( type ) ), m_type( type ) {}
            void show( const void* value ) override
            {
                const i64 current = reflect::read_enum( m_type, value );
                for( std::size_t i = 0; i < m_type.enumerators.size(); ++i )
                {
                    if( m_type.enumerators[ i ].value == current )
                    {
                        m_choice.set_selected( static_cast<u32>( i ) );
                    }
                }
            }
            bool apply( void* value, field_frame& ) override
            {
                const std::optional<u32> index = chosen();
                if( !index || *index >= m_type.enumerators.size() )
                {
                    return false;
                }
                reflect::write_enum( m_type, value, m_type.enumerators[ *index ].value );
                return true;
            }

        private:
            const type_info& m_type;
        };

        class variant_editor final : public choice_editor
        {
        public:
            variant_editor( const field_services& s, ui::node parent, const type_info& type )
                : choice_editor( s, parent, alternative_names( type ) ), m_type( type )
            {
            }
            void show( const void* value ) override { m_choice.set_selected( static_cast<u32>( m_type.variant_index( value ) ) ); }
            bool apply( void* value, field_frame& ) override
            {
                m_reshaped = false;
                const std::optional<u32> index = chosen();
                if( !index || *index >= m_type.alternatives.size() )
                {
                    return false;
                }
                m_type.variant_emplace( value, *index );
                m_reshaped = true;
                return true;
            }

        private:
            const type_info& m_type;
        };

        class optional_editor final : public field_editor
        {
        public:
            optional_editor( const field_services& s, ui::node parent, const type_info& type ) : field_editor( s.doc ), m_s( s ), m_type( type ), m_check( s.doc, s.input, parent ) {}
            void show( const void* value ) override { m_check.set_checked( m_type.has_value( value ) ); }
            bool apply( void* value, field_frame& ) override
            {
                m_reshaped = false;
                m_check.process();
                if( !m_check.changed() )
                {
                    return false;
                }
                if( m_check.checked() )
                {
                    m_type.emplace_value( value );
                }
                else
                {
                    m_type.reset_value( value );
                }
                m_reshaped = true;
                return true;
            }
            ui::node box() const noexcept override { return m_check.box(); }

        private:
            field_services m_s;
            const type_info& m_type;
            ui::checkbox m_check;
        };

        // 配列: 「n 個」と「＋」(最後に足す)。要素の行はパネルが作る
        class array_editor final : public field_editor
        {
        public:
            array_editor( const field_services& s, ui::node parent, const type_info& type ) : field_editor( s.doc ), m_s( s ), m_type( type )
            {
                m_count = s.doc.create_text( parent, "" );
                s.doc.set_classes( m_count, "insp-readonly" );
                m_add = s.doc.create( parent, "insp-mini", row_layout() );
                s.doc.set_classes( s.doc.create_icon( m_add, "plus" ), "insp-mini-icon" );
            }
            void show( const void* value ) override { set_text_if_changed( m_s.doc, m_count, m_s.texts.format( "inspector.items", m_type.array_size( value ) ) ); }
            bool apply( void* value, field_frame& ) override
            {
                m_reshaped = false;
                if( !m_s.input.clicked( m_add ) )
                {
                    return false;
                }
                m_type.array_insert( value, m_type.array_size( value ) );
                m_reshaped = true;
                return true;
            }
            ui::node box() const noexcept override { return m_count; }
            ui::node add_box() const noexcept override { return m_add; }

        private:
            field_services m_s;
            const type_info& m_type;
            ui::node m_count;
            ui::node m_add;
        };

        // --- 指すもの(アセット・エンティティ) ---

        // アセットのフィールドが指すもの: asset::asset<T>(型の操作で読む)か、アセットの GUID(種類は項目のウィジェット名 "asset_id:<種類>")
        class asset_reference
        {
        public:
            static asset_reference handle( const type_info& type ) noexcept { return asset_reference( &type, type.asset_type ); }
            static asset_reference id( std::string_view kind_name ) noexcept { return asset_reference( nullptr, kind_name ); }

            std::string_view asset_type() const noexcept { return m_asset_type; }
            bool settable() const noexcept { return m_handle == nullptr || static_cast<bool>( m_handle->asset_load ); }   // 読む関数があるか
            guid get( const void* value ) const { return m_handle != nullptr ? m_handle->asset_id( value ) : *static_cast<const guid*>( value ); }
            void set( void* value, const guid& next ) const   // 空の GUID なら外す
            {
                if( m_handle == nullptr )
                {
                    *static_cast<guid*>( value ) = next;
                }
                else if( !next )
                {
                    m_handle->asset_reset( value );
                }
                else
                {
                    m_handle->asset_load( value, next );
                }
            }
            // 読み込みの状態(GUID なら無し)
            std::optional<asset::asset_state> status( const void* value ) const
            {
                if( m_handle == nullptr )
                {
                    return std::nullopt;
                }
                return m_handle->asset_failed( value ) ? asset::asset_state::failed
                       : m_handle->asset_ready( value ) ? asset::asset_state::ready
                                                        : asset::asset_state::loading;
            }

        private:
            asset_reference( const type_info* handle_type, std::string_view kind_name ) noexcept : m_handle( handle_type ), m_asset_type( kind_name ) {}

            const type_info* m_handle;   // asset<T> の型(GUID なら無し)
            std::string_view m_asset_type;
        };

        // アセットのフィールド(見た目・一覧・落としたマークは asset_slot。ここは値の読み書きと、インスペクタの落とす仕組みへのつなぎ)
        class asset_editor final : public field_editor
        {
        public:
            // empty_text: 空のときのテキストのキー(一覧の先頭にも使う)
            asset_editor( const field_services& s, ui::node parent, asset_reference reference, std::string_view empty_text = "inspector.none",
                          std::string_view fallback_note = {} )
                : field_editor( s.doc ), m_s( s ),
                  m_ref( reference ),
                  m_slot( { .doc = s.doc,
                            .input = s.input,
                            .root = s.root,
                            .parent = parent,
                            .type = std::string( reference.asset_type() ),
                            .empty_text = std::string( s.texts( empty_text ) ),
                            .missing_text = std::string( s.texts( "inspector.asset_missing" ) ),
                            .fallback_note = fallback_note.empty() ? std::string() : std::string( s.texts( fallback_note ) ),
                            .icon = std::string( asset_icon( reference.asset_type() ) ),
                            .assets = s.assets,
                            .pickable = reference.settable() } )
            {
            }
            void show( const void* value ) override
            {
                const std::optional<asset::asset_state> state = m_ref.status( value );
                m_slot.show( m_ref.get( value ), state == asset::asset_state::loading  ? m_s.texts( "inspector.asset_loading" )
                                                 : state == asset::asset_state::failed ? m_s.texts( "inspector.asset_failed" )
                                                                                       : std::string_view() );
            }
            // 直したのは、指すアセットが変わったときだけ(同じものを選び直しても直していない)
            bool apply( void* value, field_frame& ) override
            {
                m_slot.process();
                const std::optional<guid> next = m_slot.changed();
                if( !next || *next == m_ref.get( value ) )
                {
                    return false;
                }
                m_ref.set( value, *next );
                return true;
            }
            bool accepts( const drag_payload& drag ) const noexcept override { return m_slot.accepts( drag ); }
            bool mark_drop( bool ok, glm::vec2 cursor ) override { return m_slot.mark_drop( ok, cursor ); }
            bool drop( void* value, const drag_payload& drag, glm::vec2 ) override
            {
                if( !accepts( drag ) || m_ref.get( value ) == drag.asset->id )
                {
                    return false;
                }
                m_ref.set( value, drag.asset->id );
                return true;
            }
            ui::node box() const noexcept override { return m_slot.box(); }
            ui::node clear_box() const noexcept override { return m_slot.clear_box(); }
            ui::context_menu* menu() noexcept override { return &m_slot.menu(); }
            void set_fallback( const guid& id ) { m_slot.set_fallback( id ); }   // 空のフィールドで代わりに使われるもの

        private:
            field_services m_s;
            asset_reference m_ref;
            asset_slot m_slot;
        };

        // エンティティのフィールド: 箱(アイコン・名前)と ×。ダブルクリックで指す先を選ぶ
        class entity_editor final : public field_editor
        {
        public:
            entity_editor( const field_services& s, ui::node parent, const type_info& type ) : field_editor( s.doc ), m_s( s ), m_type( type )
            {
                ui::layout_style layout = grow_layout();
                layout.direction = ui::flex_direction::row;
                layout.align_items = ui::align::center;
                m_box = s.doc.create( parent, "insp-ref", layout );
                s.doc.set_classes( s.doc.create_icon( m_box, "cube" ), "insp-ref-icon" );
                m_text = s.doc.create_text( m_box, "", {}, grow_layout() );
                s.doc.set_classes( m_text, "insp-ref-text" );
                m_clear = s.doc.create( parent, "insp-mini", row_layout() );
                s.doc.set_classes( s.doc.create_icon( m_clear, "x" ), "insp-mini-icon" );
            }
            void show( const void* value ) override
            {
                const entt::entity e = target( value );
                set_text_if_changed( m_s.doc, m_text, e != entt::null ? entity_label( m_s.registry, e ) : std::string( m_s.texts( "inspector.none" ) ) );
                m_s.doc.toggle_class( m_box, "insp-ref-empty", e == entt::null );
            }
            bool apply( void* value, field_frame& frame ) override
            {
                if( m_s.input.clicked( m_clear ) && reflect::read_entity( value ) != m_type.null_entity )
                {
                    reflect::write_entity( value, m_type.null_entity );
                    return true;
                }
                if( m_s.input.double_clicked( m_box ) )
                {
                    frame.select = target( value );   // 指す先を選ぶ
                }
                return false;
            }
            bool accepts( const drag_payload& drag ) const noexcept override { return drag.entity != entt::null && m_s.registry.valid( drag.entity ); }
            bool drop( void* value, const drag_payload& drag, glm::vec2 ) override
            {
                if( !accepts( drag ) )
                {
                    return false;
                }
                reflect::write_entity( value, entt::to_integral( drag.entity ) );
                return true;
            }
            bool mark_drop( bool ok, glm::vec2 cursor ) override
            {
                const bool hover = ok && m_s.doc.displayed( m_box ) && m_s.doc.bounds( m_box ).contains( cursor );
                m_s.doc.toggle_class( m_box, "insp-drop-ok", ok );
                m_s.doc.toggle_class( m_box, "insp-drop-hover", hover );
                return hover;
            }
            ui::node box() const noexcept override { return m_box; }
            ui::node clear_box() const noexcept override { return m_clear; }

        private:
            entt::entity target( const void* value ) const
            {
                const u32 raw = reflect::read_entity( value );
                const entt::entity e = static_cast<entt::entity>( raw );
                return raw != m_type.null_entity && m_s.registry.valid( e ) ? e : entt::null;
            }

            field_services m_s;
            const type_info& m_type;
            ui::node m_box;
            ui::node m_text;
            ui::node m_clear;
        };

        // mesh_renderer::materials(scene::field_editors::material_slots): メッシュのマテリアルのスロットの数だけのフィールド(スロットの名前と、
        // アセットのフィールド。名前が無ければ番号)。増やしも減らしもしない。空のフィールドは既定のマテリアル。フィールドに入れるとその番号まで空で埋め、空にすると末尾の空を詰める
        // (保存の形は配列)。メッシュが無い・読み込み中ならフィールドの代わりに理由
        class material_slots_editor final : public field_editor
        {
        public:
            using slots = decltype( scene::mesh_renderer::materials );

            material_slots_editor( const field_services& s, ui::node parent, const type_info& type ) : field_editor( s.doc ), m_s( s ), m_element( *type.element )
            {
                ui::layout_style column = column_layout();
                column.flex_grow = 1.0f;
                column.min_width = ui::length::px( 0.0f );
                column.gap = glm::vec2( 3.0f );
                m_column = s.doc.create( parent, column );
                m_note = s.doc.create_text( m_column, "" );
                s.doc.set_classes( m_note, "insp-readonly" );
            }
            void set_owner( const void* owner ) override { m_owner = static_cast<const scene::mesh_renderer*>( owner ); }
            void show( const void* value ) override
            {
                sync();
                const slots& current = *static_cast<const slots*>( value );
                const render::gpu_mesh* mesh = m_owner != nullptr ? m_owner->mesh.get() : nullptr;
                for( std::size_t i = 0; i < m_slots.size(); ++i )
                {
                    // 空のフィールドはメッシュのスロットの既定のマテリアルで描く(無ければエンジンの既定)
                    m_slots[ i ].editor->set_fallback( mesh != nullptr && i < mesh->default_materials.size() ? mesh->default_materials[ i ] : guid{} );
                    m_scratch[ i ] = at( current, i );
                    m_slots[ i ].editor->show( &m_scratch[ i ] );
                }
            }
            bool apply( void* value, field_frame& frame ) override
            {
                m_reshaped = false;
                sync();
                slots& current = *static_cast<slots*>( value );
                for( std::size_t i = 0; i < m_slots.size(); ++i )
                {
                    m_scratch[ i ] = at( current, i );
                    if( m_slots[ i ].editor->apply( &m_scratch[ i ], frame ) )
                    {
                        store( current, i );
                        return true;
                    }
                }
                return false;
            }
            bool accepts( const drag_payload& drag ) const noexcept override
            {
                return !m_slots.empty() && m_slots.front().editor->accepts( drag );
            }
            bool mark_drop( bool ok, glm::vec2 cursor ) override
            {
                bool hover = false;
                for( slot_row& row : m_slots )
                {
                    hover = row.editor->mark_drop( ok, cursor ) || hover;
                }
                return hover;
            }
            bool drop( void* value, const drag_payload& drag, glm::vec2 cursor ) override
            {
                slots& current = *static_cast<slots*>( value );
                for( std::size_t i = 0; i < m_slots.size(); ++i )
                {
                    if( m_slots[ i ].editor->mark_drop( true, cursor ) )
                    {
                        m_scratch[ i ] = at( current, i );
                        if( m_slots[ i ].editor->drop( &m_scratch[ i ], drag, cursor ) )
                        {
                            store( current, i );
                            return true;
                        }
                    }
                }
                return false;
            }
            ui::node box() const noexcept override { return m_column; }
            field_editor* slot( std::size_t index ) noexcept override { return index < m_slots.size() ? m_slots[ index ].editor.get() : nullptr; }

        private:
            struct slot_row
            {
                ui::node line;
                std::unique_ptr<asset_editor> editor;
            };

            static render::material_asset at( const slots& current, std::size_t i ) { return i < current.size() ? current[ i ] : render::material_asset{}; }

            // フィールド(メッシュのマテリアルのスロットの名前)。読めていなければ無しと、理由のテキスト
            std::vector<std::string> wanted( std::string& note ) const
            {
                if( m_owner == nullptr || !m_owner->mesh.id() )
                {
                    note = m_s.texts( "inspector.no_mesh" );
                    return {};
                }
                switch( m_owner->mesh.state() )
                {
                case asset::asset_state::loading: note = m_s.texts( "inspector.mesh_loading" ); return {};
                case asset::asset_state::failed: note = m_s.texts( "inspector.asset_failed" ); return {};
                case asset::asset_state::ready: break;
                }
                return m_owner->mesh.get()->material_slots;
            }

            // フィールドをメッシュのスロットに合わせる(変わったときだけ作り直す)
            void sync()
            {
                std::string note;
                std::vector<std::string> names = wanted( note );
                set_text_if_changed( m_s.doc, m_note, note );
                m_s.doc.toggle_class( m_note, "insp-hidden", !names.empty() );
                if( names == m_names )
                {
                    return;
                }
                m_names = std::move( names );
                const std::size_t count = m_names.size();
                for( slot_row& row : m_slots )
                {
                    row.editor.reset();
                    m_s.doc.destroy( row.line );
                }
                m_slots.clear();
                m_scratch.assign( count, {} );
                for( std::size_t i = 0; i < count; ++i )
                {
                    ui::layout_style line = row_layout();
                    line.gap = glm::vec2( 4.0f );
                    slot_row row{ .line = m_s.doc.create( m_column, line ) };
                    m_s.doc.set_classes( m_s.doc.create_text( row.line, m_names[ i ].empty() ? std::format( "#{}", i ) : m_names[ i ] ), "insp-slot-index" );
                    row.editor = std::make_unique<asset_editor>( m_s, row.line, asset_reference::handle( m_element ), "inspector.mesh_material",
                                                                 "inspector.mesh_default" );
                    m_slots.push_back( std::move( row ) );
                }
            }

            // フィールド i(m_scratch)を配列に書く。後ろの空は詰める(空はメッシュの既定のマテリアル)
            void store( slots& current, std::size_t i )
            {
                const std::size_t before = current.size();
                if( i >= current.size() )
                {
                    current.resize( i + 1 );
                }
                current[ i ] = m_scratch[ i ];
                while( !current.empty() && !current.back().id() )
                {
                    current.pop_back();
                }
                m_reshaped = current.size() != before;
            }

            field_services m_s;
            const type_info& m_element;
            const scene::mesh_renderer* m_owner = nullptr;
            ui::node m_column;
            ui::node m_note;
            std::vector<std::string> m_names;   // 今のフィールド(スロットの名前)
            std::vector<slot_row> m_slots;
            std::vector<render::material_asset> m_scratch;   // フィールドごとの今の値(配列の外のフィールドは空)
        };

        class guid_editor final : public field_editor
        {
        public:
            guid_editor( const field_services& s, ui::node parent ) : field_editor( s.doc ), m_doc( s.doc )
            {
                m_text = s.doc.create_text( parent, "" );
                s.doc.set_classes( m_text, "insp-readonly" );
            }
            void show( const void* value ) override { set_text_if_changed( m_doc, m_text, static_cast<const guid*>( value )->to_string() ); }
            bool apply( void*, field_frame& ) override { return false; }
            ui::node box() const noexcept override { return m_text; }

        private:
            ui::document& m_doc;
            ui::node m_text;
        };
    }

    std::unique_ptr<field_editor> make_field_editor( const reflect::type_info& type, const field_services& services, ui::node parent,
                                                     std::string_view editor_name )
    {
        if( editor_name == scene::field_editors::material_slots )
        {
            NE_ASSERT( type.kind == kind::array );
            return std::make_unique<material_slots_editor>( services, parent, type );
        }
        if( editor_name == scene::field_editors::color || editor_name == scene::field_editors::hdr_color )
        {
            return field_detail::make_color_editor( services, parent, type, editor_name == scene::field_editors::hdr_color );
        }
        if( editor_name.starts_with( scene::field_editors::range_prefix ) && type.kind == kind::floating )
        {
            if( auto slider = field_detail::make_range_editor( services, parent, type, editor_name ) )
            {
                return slider;
            }
        }
        if( editor_name.starts_with( scene::field_editors::asset_id_prefix ) )   // アセットの GUID
        {
            NE_ASSERT( type.kind == kind::guid );
            return std::make_unique<asset_editor>( services, parent, asset_reference::id( editor_name.substr( scene::field_editors::asset_id_prefix.size() ) ) );
        }
        switch( type.kind )
        {
        case kind::boolean: return std::make_unique<bool_editor>( services, parent );
        case kind::signed_integer:
        case kind::unsigned_integer:
        case kind::floating: return std::make_unique<scalar_editor>( services, parent, type );
        case kind::vector: return std::make_unique<vector_editor>( services, parent, type );
        case kind::quaternion: return std::make_unique<rotation_editor>( services, parent );
        case kind::string: return std::make_unique<string_editor>( services, parent );
        case kind::enumeration: return std::make_unique<enum_editor>( services, parent, type );
        case kind::optional: return std::make_unique<optional_editor>( services, parent, type );
        case kind::variant: return std::make_unique<variant_editor>( services, parent, type );
        case kind::array: return std::make_unique<array_editor>( services, parent, type );
        case kind::asset: return std::make_unique<asset_editor>( services, parent, asset_reference::handle( type ) );
        case kind::entity: return std::make_unique<entity_editor>( services, parent, type );
        case kind::guid: return std::make_unique<guid_editor>( services, parent );
        case kind::structure: break;
        }
        return nullptr;
    }

    shared_style_sheet field_editor_sheet( ui::document& doc ) { return shared_style_sheet( doc, "editor_inspector_fields.nss", field_style ); }

    field_editor::field_editor( ui::document& doc ) : m_sheet( field_editor_sheet( doc ) ) {}

}
