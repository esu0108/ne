#pragma once

// テストでファイルを丸ごと読む(ne/core/file.h。読めなければ空)

#include "ne/core/file.h"

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

namespace ne::test
{
    inline std::vector<std::byte> read_file( const std::filesystem::path& path ) { return read_binary_file( path ).value_or( std::vector<std::byte>() ); }

    inline std::string read_text( const std::filesystem::path& path ) { return read_text_file( path ).value_or( std::string() ); }
}
