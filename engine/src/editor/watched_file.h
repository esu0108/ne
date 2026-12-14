#pragma once

// 元ファイルを外で書き換えたかを知る(エディタのタブ・UI のプレビュー・ローカライズの表・アセットの読み直し・プロジェクトの索引が使う)。
//
// - file_time(): ファイルの更新の時刻(読めなければ {}。無いファイルは「時刻 {}」として比べる)
// - watched_file: 1 つのファイルのパスと、最後に見た更新の時刻。読んだ・書いたときに seen() で覚え直し、changed() で比べる。
//   並べたもの(フォルダの中身)は == で比べる(ファイルが増えた・消えたも分かる)
// - poll_timer: 一定の間隔(秒)ごとに due() が true(更新の時刻を見る頃合い。毎フレームは見ない)

#include <filesystem>
#include <utility>

namespace ne::editor
{
    std::filesystem::file_time_type file_time( const std::filesystem::path& file );

    class watched_file
    {
    public:
        watched_file() = default;
        explicit watched_file( std::filesystem::path file );   // 今の時刻を覚える

        const std::filesystem::path& path() const noexcept { return m_path; }
        std::filesystem::file_time_type time() const noexcept { return m_time; }
        void move_to( std::filesystem::path to ) { m_path = std::move( to ); }   // 名前が変わった(時刻はそのまま)

        void seen() { m_time = file_time( m_path ); }               // 今の時刻を覚える(読んだ・書いた)
        bool changed() const { return file_time( m_path ) != m_time; }
        bool refresh();   // 変わっていれば覚え直して true

        friend bool operator==( const watched_file&, const watched_file& ) = default;

    private:
        std::filesystem::path m_path;
        std::filesystem::file_time_type m_time{};
    };

    class poll_timer
    {
    public:
        static constexpr float default_interval = 0.5f;   // 秒

        bool due( float delta_time, float interval = default_interval );   // interval 秒たった(数え直す)

    private:
        float m_elapsed = 0.0f;
    };
}
