#include "sound_document.h"

#include "editor_theme.h"
#include "panel_helpers.h"

#include "ne/asset/source_types.h"
#include "ne/core/utf8.h"
#include "ne/platform/platform.h"
#include "ne/ui/icons.h"
#include "ne/ui/style_sheet.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>

namespace ne::editor
{
    namespace
    {
        constexpr std::string_view style = R"nss(
.snd-root { padding: 6px; gap: 6px; }
.snd-bar { height: 28px; gap: 8px; }
.snd-button { width: 28px; height: 24px; border-radius: 4px; justify-content: center; cursor: pointer; color: $text-body; background: $hover-soft; }
.snd-button:hover { background: $hover; }
.snd-button.snd-playing { background: $accent-33; color: $accent-text; }
.snd-icon { width: 14px; height: 14px; }
.snd-volume { width: 64px; }
.snd-percent { font-size: 11px; color: $text-faint; }
.snd-button.snd-muted { color: $text-faint; }
.snd-time { font-size: 12px; color: $text-body; white-space: nowrap; }
.snd-format { font-size: 11px; color: $text-faint; white-space: nowrap; }
.snd-body { gap: 8px; }
.snd-side { width: 230px; gap: 4px; padding-left: 8px; }
.snd-heading { height: 22px; padding: 6px 0 2px; font-size: 11px; color: $text-faint; white-space: nowrap; }
.snd-row { height: 26px; gap: 6px; }
.snd-label { width: 64px; font-size: 12px; color: $text-label; white-space: nowrap; }
.snd-field { height: 24px; border-radius: 4px; background: $field; border: 1px $border; padding: 0 6px; }
.snd-seconds { font-size: 11px; color: $text-faint; white-space: nowrap; }
.snd-message { font-size: 11px; color: $warning; padding: 2px 0; }
)nss";

        std::optional<u64> parse_frames( std::string_view text )
        {
            if( text.empty() )
            {
                return std::nullopt;
            }
            u64 value = 0;
            const auto [ end, ec ] = std::from_chars( text.data(), text.data() + text.size(), value );
            return ec == std::errc() && end == text.data() + text.size() ? std::optional<u64>( value ) : std::nullopt;
        }

        std::string frames_text( std::optional<u64> frames ) { return frames ? std::to_string( *frames ) : std::string(); }

        // 0:12.345 / 1:02:03.000
        std::string clock( double seconds )
        {
            const u64 ms = static_cast<u64>( std::max( seconds, 0.0 ) * 1000.0 + 0.5 );
            const u64 h = ms / 3600000;
            const u64 m = ms / 60000 % 60;
            const u64 s = ms / 1000 % 60;
            return h > 0 ? std::format( "{}:{:02}:{:02}.{:03}", h, m, s, ms % 1000 ) : std::format( "{}:{:02}.{:03}", m, s, ms % 1000 );
        }
    }

    // --- 設定 ---

    std::string sound_settings_state( const cook::sound_settings& settings )
    {
        return std::format( "{}\x1e{}\x1e{}\x1e{}", settings.stream ? 1 : 0, settings.quality, frames_text( settings.loop_start ),
                            frames_text( settings.loop_end ) );
    }

    cook::sound_settings sound_settings_from_state( std::string_view state )
    {
        const std::vector<std::string_view> parts = split_states( state );
        cook::sound_settings s;
        if( parts.size() == 4 )
        {
            s.stream = parts[ 0 ] == "1";
            float q = s.quality;
            if( std::from_chars( parts[ 1 ].data(), parts[ 1 ].data() + parts[ 1 ].size(), q ).ec == std::errc() )
            {
                s.quality = q;
            }
            s.loop_start = parse_frames( parts[ 2 ] );
            s.loop_end = parse_frames( parts[ 3 ] );
        }
        return s;
    }

    namespace
    {
        constexpr meta_settings_format<cook::sound_settings> sound_meta_format{ .read = &cook::read_sound_settings,
                                                                                .write = &cook::write_sound_settings,
                                                                                .state = &sound_settings_state,
                                                                                .from_state = &sound_settings_from_state };
    }

    // 元ファイルを読んでデコードする(ワーカー)
    struct sound_document::decode_task final : job::task
    {
        std::filesystem::path file;
        result<cook::pcm_sound> decoded = make_error( "" );

        void execute( job::range, u32 ) override
        {
            auto bytes = platform::read_file( file );
            decoded = bytes ? cook::decode_sound( bytes.value(), asset::lower_extension( file ) ) : result<cook::pcm_sound>( bytes.error() );
        }
    };

    // --- タブ ---

    std::string_view sound_document::style_text() noexcept { return style; }

    sound_document::sound_document( sound_document_desc desc )
        : meta_settings_document( std::move( desc.file ), sound_meta_format, std::move( desc.saved ) ), m_doc( desc.host.doc ), m_input( desc.host.input ),
          m_texts( desc.host.texts ), m_clipboard( desc.host.clipboard ), m_preview( desc.preview ), m_jobs( desc.jobs ), m_panels{ desc.panel }
    {
        m_sheet = shared_style_sheet( m_doc, "editor_sound_document.nss", style );

        ui::layout_style& view = m_doc.edit_layout( desc.host.view );
        view.direction = ui::flex_direction::column;
        ui::layout_style root_layout = column_layout();
        root_layout.flex_grow = 1.0f;
        const ui::node root = m_doc.create( desc.host.view, "snd-root", root_layout );

        const ui::node bar = m_doc.create( root, "snd-bar", row_layout() );
        m_play = m_doc.create( bar, "snd-button", row_layout() );
        m_play_icon = m_doc.create_icon( m_play, "play" );
        m_doc.add_class( m_play_icon, "snd-icon" );
        m_time = m_doc.create_text( bar, "" );
        m_doc.add_class( m_time, "snd-time" );
        m_loop_preview = std::make_unique<ui::checkbox>( m_doc, m_input, bar, m_texts( "sound.loop_preview" ) );
        m_loop_preview->set_checked( true );
        m_mute = m_doc.create( bar, "snd-button", row_layout() );
        m_mute_icon = m_doc.create_icon( m_mute, "volume" );
        m_doc.add_class( m_mute_icon, "snd-icon" );
        m_volume = std::make_unique<ui::number_field>(
            m_doc, m_input, bar, ui::number_field_options{ .min = 0.0, .max = 100.0, .step = 0.5, .decimals = 0, .integer = true, .board = m_clipboard } );
        m_doc.add_class( m_volume->box(), "snd-volume" );
        m_doc.add_class( m_doc.create_text( bar, "%" ), "snd-percent" );
        m_format = m_doc.create_text( bar, "" );
        m_doc.add_class( m_format, "snd-format" );

        m_message = m_doc.create_text( root, "" );
        m_doc.add_class( m_message, "snd-message" );

        ui::layout_style body_layout = row_layout();
        body_layout.flex_grow = 1.0f;
        body_layout.align_items = ui::align::stretch;
        const ui::node body = m_doc.create( root, "snd-body", body_layout );
        m_waveform = std::make_unique<sound_waveform>( m_doc, m_input, body );

        const ui::node side = m_doc.create( body, "snd-side", column_layout() );
        m_doc.add_class( m_doc.create_text( side, m_texts( "sound.settings" ) ), "snd-heading" );
        m_stream = std::make_unique<ui::checkbox>( m_doc, m_input, side, m_texts( "sound.stream" ) );
        const ui::node quality_row = m_doc.create( side, "snd-row", row_layout() );
        m_doc.add_class( m_doc.create_text( quality_row, m_texts( "sound.quality" ) ), "snd-label" );
        m_quality = std::make_unique<ui::number_field>(
            m_doc, m_input, quality_row, ui::number_field_options{ .min = -0.1, .max = 1.0, .step = 0.005, .decimals = 2, .board = m_clipboard }, grow_layout() );

        m_doc.add_class( m_doc.create_text( side, m_texts( "sound.loop" ) ), "snd-heading" );
        const auto loop_row = [ & ]( std::string_view label, std::unique_ptr<ui::text_field>& field, ui::node& seconds ) {
            const ui::node row = m_doc.create( side, "snd-row", row_layout() );
            m_doc.add_class( m_doc.create_text( row, label ), "snd-label" );
            field = std::make_unique<ui::text_field>( m_doc, m_input, row, editor_field_options( 12.0f, m_clipboard ), grow_layout() );
            m_doc.add_class( field->box(), "snd-field" );
            seconds = m_doc.create_text( side, "" );
            m_doc.add_class( seconds, "snd-seconds" );
        };
        loop_row( m_texts( "sound.loop_start" ), m_loop_start, m_loop_start_seconds );
        loop_row( m_texts( "sound.loop_end" ), m_loop_end, m_loop_end_seconds );

        load_meta();
        start_decode();
        show_settings();
    }

    sound_document::~sound_document()
    {
        if( m_decode && m_jobs != nullptr )
        {
            m_jobs->wait( *m_decode );
        }
        stop();
        m_volume.reset();
        m_loop_start.reset();
        m_loop_end.reset();
        m_quality.reset();
        m_waveform.reset();
    }

    std::string sound_document::title() const { return path_to_utf8( file().filename() ); }

    std::string sound_document::file_name() const { return m_texts.format( "document.sound", title() ); }

    std::string sound_document::status() const
    {
        if( !m_pcm )
        {
            return m_decode ? std::string( m_texts( "sound.loading" ) ) : problem();
        }
        return m_texts.format( "sound.status", m_pcm->sample_rate, m_pcm->channels,
                               clock( static_cast<double>( m_pcm->frame_count() ) / m_pcm->sample_rate ) );
    }

    bool sound_document::typing() const
    {
        return m_loop_start->focused() || m_loop_end->focused() || m_quality->editing() || m_volume->editing();
    }

    bool sound_document::interacting() const { return m_waveform->dragging() || m_quality->dragging(); }

    void sound_document::start_decode()
    {
        m_decode = std::make_unique<decode_task>();
        m_decode->file = file();
        if( m_jobs == nullptr )
        {
            m_decode->execute( {}, 0 );
            finish_decode( std::move( m_decode->decoded ) );
            return;
        }
        m_jobs->submit( *m_decode );
        show_settings();
    }

    void sound_document::finish_decode( result<cook::pcm_sound> pcm )
    {
        m_decode.reset();
        if( !pcm )
        {
            m_problem = m_texts.format( "sound.unreadable", pcm.error().message );
            show_settings();
            return;
        }
        m_pcm = std::move( pcm ).value();
        m_waveform->set_samples( m_pcm->channels, m_pcm->samples );
        m_doc.set_text( m_format, m_texts.format( "sound.status", m_pcm->sample_rate, m_pcm->channels,
                                                  clock( static_cast<double>( m_pcm->frame_count() ) / m_pcm->sample_rate ) ) );
        show_settings();
    }

    void sound_document::settings_changed()
    {
        show_settings();
        restart_if_playing();
    }

    cook::sound_loop sound_document::loop() const noexcept
    {
        if( !m_pcm )
        {
            return {};
        }
        return cook::resolve_loop( *m_pcm, settings().loop_start, settings().loop_end );
    }

    void sound_document::show_settings()
    {
        m_stream->set_checked( settings().stream );
        m_quality->set_value( settings().quality );
        m_quality->set_enabled( settings().stream );
        const cook::sound_loop resolved = loop();
        if( !m_loop_start->focused() )
        {
            m_loop_start->set_text( frames_text( settings().loop_start ) );
        }
        if( !m_loop_end->focused() )
        {
            m_loop_end->set_text( frames_text( settings().loop_end ) );
        }
        m_loop_start->set_placeholder( m_texts.format( "sound.auto", resolved.start ) );
        m_loop_end->set_placeholder( m_texts.format( "sound.auto", resolved.end ) );
        const double rate = m_pcm ? static_cast<double>( m_pcm->sample_rate ) : 1.0;
        m_doc.set_text( m_loop_start_seconds, m_pcm ? m_texts.format( "sound.seconds", clock( static_cast<double>( resolved.start ) / rate ) ) : "" );
        m_doc.set_text( m_loop_end_seconds, m_pcm ? m_texts.format( "sound.seconds", clock( static_cast<double>( resolved.end ) / rate ) ) : "" );
        if( !m_waveform->dragging() )
        {
            m_waveform->set_loop( resolved.start, resolved.end );
        }
        const bool valid = !m_pcm || ( resolved.start < resolved.end && resolved.end <= m_pcm->frame_count() );
        m_doc.set_text( m_message, m_decode         ? std::string( m_texts( "sound.loading" ) )
                                   : !problem().empty() ? problem()
                                   : valid            ? std::string()
                                                      : std::string( m_texts( "sound.bad_loop" ) ) );
    }

    // --- 試聴 ---

    const audio::sound_asset& sound_document::preview_sound()
    {
        const cook::sound_loop resolved = loop();
        if( m_preview != nullptr && m_pcm && ( !m_preview_sound || resolved != m_preview_loop ) )
        {
            m_preview_sound = m_preview->make( m_pcm->sample_rate, m_pcm->channels, m_pcm->samples, resolved.start, resolved.end );
            m_preview_loop = resolved;
        }
        return m_preview_sound;
    }

    void sound_document::play( u64 frame )
    {
        m_cursor = frame;
        if( m_preview == nullptr || !m_pcm )
        {
            return;
        }
        const audio::sound_asset& sound = preview_sound();
        (void)m_preview->play( this, sound, std::min( frame, m_pcm->frame_count() - 1 ), m_loop_preview->checked() );
    }

    void sound_document::stop()
    {
        if( m_preview != nullptr )
        {
            if( const std::optional<u64> at = m_preview->position( this ) )
            {
                m_cursor = *at;
            }
            m_preview->stop( this );
        }
    }

    bool sound_document::playing() const { return m_preview != nullptr && m_preview->playing( this ); }

    void sound_document::restart_if_playing()
    {
        if( playing() && loop() != m_preview_loop )
        {
            play( m_preview->position( this ).value_or( m_cursor ) );   // ループの範囲が変わった: 同じ位置から新しい音で
        }
    }

    std::string sound_document::time_label( u64 frame ) const
    {
        if( !m_pcm )
        {
            return {};
        }
        const double rate = static_cast<double>( m_pcm->sample_rate );
        return std::format( "{} / {}", clock( static_cast<double>( frame ) / rate ), clock( static_cast<double>( m_pcm->frame_count() ) / rate ) );
    }

    // --- 1 フレーム ---

    void sound_document::process_fields()
    {
        m_stream->process();
        if( m_stream->changed() )
        {
            cook::sound_settings next = settings();
            next.stream = m_stream->checked();
            set_settings( next, m_texts( "sound.undo_stream" ) );
        }
        m_quality->process();
        if( m_quality->changed() )
        {
            cook::sound_settings next = settings();
            next.quality = static_cast<float>( m_quality->value() );
            set_settings( next, m_texts( "sound.undo_quality" ) );
        }
        m_loop_start->process();
        m_loop_end->process();
        const auto commit = [ & ]( ui::text_field& field, field_commit& watch, std::optional<u64> cook::sound_settings::*member ) {
            if( !watch.committed( field ) )
            {
                return;
            }
            cook::sound_settings next = settings();
            const std::optional<u64> value = parse_frames( field.text() );
            if( value || field.text().empty() )   // 空は自動。数でなければ元に戻す
            {
                next.*member = value;
            }
            set_settings( next, m_texts( "sound.undo_loop" ) );
            show_settings();
        };
        commit( *m_loop_start, m_loop_start_commit, &cook::sound_settings::loop_start );
        commit( *m_loop_end, m_loop_end_commit, &cook::sound_settings::loop_end );
        m_loop_preview->process();
        if( m_loop_preview->changed() && playing() )
        {
            play( m_preview->position( this ).value_or( m_cursor ) );
        }
    }

    void sound_document::process_volume()
    {
        if( m_preview == nullptr )
        {
            return;
        }
        if( m_input.clicked( m_mute ) )
        {
            m_preview->set_muted( !m_preview->muted() );
        }
        m_volume->process();
        if( m_volume->changed() )
        {
            m_preview->set_volume( static_cast<float>( m_volume->value() / 100.0 ) );
            m_preview->set_muted( false );   // 音量を変えたら聞こえるように
        }
        if( m_volume->dragging() )
        {
            m_preview->hold_settings();   // ユーザー設定に残すのは離してから
        }
    }

    // 試聴の音量を見せる(ほかの音のタブで変えたものも)
    void sound_document::show_volume()
    {
        if( m_preview == nullptr )
        {
            return;
        }
        if( !m_volume->editing() && !m_volume->dragging() )
        {
            m_volume->set_value( std::round( m_preview->volume() * 100.0 ) );
        }
        if( m_shown_muted != m_preview->muted() )
        {
            m_shown_muted = m_preview->muted();
            m_doc.toggle_class( m_mute, "snd-muted", *m_shown_muted );
            m_doc.set_canvas( m_mute_icon, ui::icon_painter( *m_shown_muted ? "volume-off" : "volume" ) );
        }
    }

    void sound_document::process( const editor_frame& frame )
    {
        process_fields();
        process_volume();
        if( m_input.clicked( m_play ) )
        {
            if( playing() )
            {
                stop();
            }
            else
            {
                play( m_cursor );
            }
        }
        m_waveform->process( frame.raw, frame.delta_time );
        if( const std::optional<u64> seek = m_waveform->seek_requested() )
        {
            play( *seek );
        }
        if( const std::optional<loop_edit>& edit = m_waveform->loop_edited() )
        {
            cook::sound_settings next = settings();
            next.loop_start = edit->start;
            next.loop_end = edit->end;
            set_settings( next, m_texts( "sound.undo_loop" ) );
        }
    }

    void sound_document::update( float )
    {
        if( m_decode && m_decode->done() )
        {
            finish_decode( std::move( m_decode->decoded ) );
        }
        show_volume();
        const bool now_playing = playing();
        const std::optional<u64> at = m_preview != nullptr ? m_preview->position( this ) : std::nullopt;
        m_waveform->set_playhead( at ? at : std::optional<u64>( m_cursor ) );
        m_doc.set_text( m_time, time_label( at.value_or( m_cursor ) ) );
        if( now_playing != m_was_playing )
        {
            m_was_playing = now_playing;
            m_doc.toggle_class( m_play, "snd-playing", now_playing );
            m_doc.set_canvas( m_play_icon, ui::icon_painter( now_playing ? "stop" : "play" ) );
        }
    }
}
