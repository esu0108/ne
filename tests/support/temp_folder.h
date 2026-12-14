#pragma once

// テストの間だけある一時フォルダ(RAII)。名前はプロセスとテストごとに一意(ctest -j で並べても、前の失敗が残っていてもぶつからない)。
// 作るときに空にして作り、破棄で消す(消せなくても例外は投げない)。一時のファイルを書くテストは全部これを使う

#include <cstddef>
#include <filesystem>
#include <span>
#include <string_view>

namespace ne::test
{
    class temp_folder final
    {
    public:
        // tag はフォルダの名前に入れるマーカー(残ったときにどのテストのものか分かるように)
        explicit temp_folder( std::string_view tag = "test" );
        ~temp_folder();
        temp_folder( const temp_folder& ) = delete;
        temp_folder& operator=( const temp_folder& ) = delete;

        const std::filesystem::path& path() const noexcept { return m_path; }
        std::filesystem::path operator/( const std::filesystem::path& relative ) const { return m_path / relative; }
        void write( std::string_view file_name, std::span<const std::byte> data ) const;

    private:
        std::filesystem::path m_path;
    };

    // path を消す(無くても・消せなくても例外を投げない)。消せたか、もともと無ければ true
    bool remove_folder( const std::filesystem::path& path ) noexcept;
}
