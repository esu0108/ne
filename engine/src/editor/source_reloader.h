#pragma once

// エディタのアセットの読み直し(app::asset_reloader の実装。editor_assets が持ち、runtime に差し込む)。
//
// - 読むファイルは元のアセットのフォルダの元のファイル(無ければ変換済みのファイル)。エディタで保存すれば、変換し直さなくても効く
// - poll() が interval 秒ごとに監視しているファイルの更新の時刻を調べ、変わったものの関数を呼ぶ(エディタのフレームの始め)
// - ゲームの実行ファイルには入らない(ne_editor)。runtime に差し込むのはこれだけ(エディタのフック runtime::set_reloader())

#include "ne/app/asset_reloader.h"

#include "watched_file.h"

#include <filesystem>
#include <vector>

namespace ne::app
{
    class runtime;
}

namespace ne::editor
{
    class source_reloader final : public app::asset_reloader
    {
    public:
        explicit source_reloader( std::filesystem::path source_root );
        ~source_reloader() override;
        source_reloader( source_reloader&& ) = delete;
        source_reloader& operator=( source_reloader&& ) = delete;

        void attach( app::runtime& rt );   // rt.reloader() をこれにする(壊すときに外す)
        void detach() noexcept;
        void poll( float delta_time, float interval = poll_timer::default_interval );

        std::filesystem::path file_of( const asset::asset_entry& entry ) const override;
        u64 watch( const asset::asset_entry& entry, changed_function changed ) override;
        void unwatch( u64 id ) noexcept override;

        std::size_t watching() const noexcept { return m_watches.size(); }

    private:
        struct entry_watch
        {
            u64 id = 0;
            watched_file file;
            changed_function changed;
        };

        std::filesystem::path m_root;
        std::vector<entry_watch> m_watches;
        u64 m_next = 1;
        poll_timer m_poll;
        app::runtime* m_runtime = nullptr;
    };
}
