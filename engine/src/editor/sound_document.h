#pragma once

// 音の元ファイル(.wav・.flac・.mp3・.ogg)を editor_document として開く(オーディオのワークスペースの、アセットの上のタブ)。
// 直すのは隣のメタファイル(.nmeta)の変換の設定で、元ファイルは変えない。
//
// - 上の帯: 再生・停止、今の位置と長さ、「ループで試す」、試聴の音量(スピーカーを押すとミュート。数のフィールドは 0〜100。
//   audio_preview の値で、どの音のタブも同じ)、形式(サンプリングレート・チャンネル)
// - 真ん中: 波形(sound_waveform)。ループの範囲のマークをドラッグして直す。押した所から鳴らす
// - 右: 変換の設定(ストリーミング・品質)とループの開始・終了(フレーム。空なら自動で、自動の値を薄く出す。横に秒)
// - 直すと ● が付き、元に戻せる(snapshot_history に設定をコピーする)。保存でメタファイルに書き(ほかのキーは残す)、saved を呼ぶ
//   (エディタが変換し直す)
// - 試聴は元ファイルをデコードした PCM を鳴らす(audio_preview)。ループの範囲は保存の前の値でも試せる(品質は変換してから)。
//   試聴の音はループの範囲が変わったときだけ作り直す(鳴っていれば同じ位置から続ける)
// - 元ファイルは jobs があればジョブでデコードする(終わるまで「読み込み中」。試聴と波形はその後。無ければその場で)。
//   読めなければ理由を出し、設定だけ直せる

#include "ne/audio/sound.h"
#include "ne/cook/sound_import.h"
#include "ne/ui/text_field.h"
#include "ne/ui/widgets.h"

#include "audio_preview.h"
#include "field_commit.h"
#include "meta_settings_document.h"
#include "shared_style_sheet.h"
#include "sound_waveform.h"

#include "ne/job/job.h"

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace ne::editor
{
    inline constexpr std::string_view sound_asset_type = "sound";   // ne_cook の種類

    // 変換の設定と、元に戻すの状態(文字)の行き来
    std::string sound_settings_state( const cook::sound_settings& settings );
    cook::sound_settings sound_settings_from_state( std::string_view state );

    struct sound_document_desc
    {
        const document_host& host;
        std::string panel;
        std::filesystem::path file;
        audio_preview* preview = nullptr;                               // 無ければ試聴しない
        job::scheduler* jobs = nullptr;                                 // 元ファイルのデコード(無ければその場で)
        cook_request saved;     // 保存した(エディタが変換し直す)
    };

    class sound_document final : public meta_settings_document<cook::sound_settings>
    {
    public:
        explicit sound_document( sound_document_desc desc );
        ~sound_document() override;
        sound_document( sound_document&& ) = delete;
        sound_document& operator=( sound_document&& ) = delete;

        std::span<const std::string> panels() const noexcept override { return m_panels; }
        std::string title() const override;
        std::string file_name() const override;
        std::string status() const override;
        void update( float delta_time ) override;
        void process( const editor_frame& frame ) override;
        bool typing() const override;
        bool interacting() const override;

        // 直す(テストとメニューが使う。settings() と set_settings())
        cook::sound_loop loop() const noexcept;   // 今の設定のループの範囲(自動を決めたもの)

        // 試聴
        void play( u64 frame );
        void stop();
        bool playing() const;

        // 調べる・テスト用
        static std::string_view style_text() noexcept;
        const std::optional<cook::pcm_sound>& decoded() const noexcept { return m_pcm; }
        // 読めなかった理由(元ファイルが読めなければその理由、でなければメタファイルの値。無ければ空)
        const std::string& problem() const noexcept { return m_problem.empty() ? meta_problem() : m_problem; }
        bool decoding() const noexcept { return m_decode != nullptr; }
        sound_waveform& waveform() noexcept { return *m_waveform; }
        ui::checkbox& stream_box() noexcept { return *m_stream; }
        ui::number_field& quality_field() noexcept { return *m_quality; }
        ui::text_field& loop_start_field() noexcept { return *m_loop_start; }
        ui::text_field& loop_end_field() noexcept { return *m_loop_end; }
        ui::node play_button() const noexcept { return m_play; }
        ui::node mute_button() const noexcept { return m_mute; }
        ui::number_field& volume_field() noexcept { return *m_volume; }

    private:
        struct decode_task;
        void settings_changed() override;   // フィールドと波形にコピー、鳴っていれば鳴らし直す
        void start_decode();
        void finish_decode( result<cook::pcm_sound> pcm );
        void show_settings();   // 設定をフィールドと波形にコピーする
        void process_fields();
        void process_volume();
        void show_volume();
        const audio::sound_asset& preview_sound();   // 今のループの範囲の試聴の音(変わったときだけ作る)
        void restart_if_playing();
        std::string time_label( u64 frame ) const;

        ui::document& m_doc;
        ui::interaction& m_input;
        const text_catalog& m_texts;
        ui::clipboard* m_clipboard;
        audio_preview* m_preview;
        job::scheduler* m_jobs;
        std::vector<std::string> m_panels;
        shared_style_sheet m_sheet;

        std::unique_ptr<decode_task> m_decode;   // デコード中(終われば update() で受け取る)
        std::optional<cook::pcm_sound> m_pcm;
        std::string m_problem;                   // 元ファイルを読めなかった理由

        ui::node m_play;
        ui::node m_play_icon;
        ui::node m_time;
        ui::node m_format;
        ui::node m_message;
        std::unique_ptr<ui::checkbox> m_loop_preview;
        ui::node m_mute;
        ui::node m_mute_icon;
        std::unique_ptr<ui::number_field> m_volume;
        std::optional<bool> m_shown_muted;   // スピーカーのアイコンに出しているもの
        std::unique_ptr<sound_waveform> m_waveform;
        std::unique_ptr<ui::checkbox> m_stream;
        std::unique_ptr<ui::number_field> m_quality;
        std::unique_ptr<ui::text_field> m_loop_start;
        std::unique_ptr<ui::text_field> m_loop_end;
        ui::node m_loop_start_seconds;
        ui::node m_loop_end_seconds;
        field_commit m_loop_start_commit;   // Enter か外を押すと決める
        field_commit m_loop_end_commit;

        audio::sound_asset m_preview_sound;
        cook::sound_loop m_preview_loop;   // m_preview_sound のループの範囲
        u64 m_cursor = 0;                  // 再生を始める位置(最後に押した所)
        bool m_was_playing = false;
    };
}
