#pragma once

// 変換済みアセットの一覧(asset_manifest.txt): GUID と元ファイルの名前から、変換済みファイルと種類を引く。

#include "ne/core/guid.h"
#include "ne/core/result.h"

#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ne::asset
{
    struct asset_entry
    {
        guid id;
        std::string type;              // アセットの種類("mesh" など)
        std::filesystem::path path;    // 変換済みのファイルの絶対パス
        std::string source;            // 元ファイル(SOURCE_ROOT からの相対パス、区切りは '/')
    };

    // 変換済みアセットの一覧(ne_cook が書き出す asset_manifest.txt)。
    // アセットは GUID で指定する。元ファイルの名前からも引ける(find_by_source())。
    //
    // - エディタは変換したものを add_or_replace() で足す・差し替える(どのスレッドからでもよい。find() と同時に呼んでよい)
    // - find() などが返すポインタは、このオブジェクトが生きている間ずっと使える(差し替えた後は前の中身のまま)
    class asset_database
    {
    public:
        asset_database();
        ~asset_database();
        asset_database( asset_database&& ) noexcept;
        asset_database& operator=( asset_database&& ) noexcept;

        static result<asset_database> load( const std::filesystem::path& assets_directory );

        const asset_entry* find( guid id ) const noexcept;
        const asset_entry* find_by_source( std::string_view source ) const noexcept;
        // 今の項目(足した順。差し替えたものは新しい方だけ)
        std::vector<const asset_entry*> entries() const;

        // 足す。同じ GUID か同じ元ファイルがあれば差し替える(前の GUID・元ファイルでは引けなくなる)
        const asset_entry& add_or_replace( asset_entry entry );

        const std::filesystem::path& directory() const noexcept { return m_directory; }

    private:
        struct table;
        std::filesystem::path m_directory;
        std::unique_ptr<table> m_table;
    };

    // マニフェスト(asset_manifest.txt)の中身。directory は変換済みのフォルダ(path をここからの相対で書く)
    inline constexpr const char* manifest_file_name = "asset_manifest.txt";
    std::string manifest_text( const std::filesystem::path& directory, std::span<const asset_entry* const> entries );
}
