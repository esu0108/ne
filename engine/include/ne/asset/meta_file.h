#pragma once

// アセットのメタファイル(<元ファイル>.nmeta)の読み書き。

#include "ne/core/guid.h"
#include "ne/core/result.h"
#include "ne/core/types.h"

#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ne::asset
{
    // 設定をメタファイルに書くときに書くキー(read_* / write_* の組で使う)
    enum class meta_keys : u8
    {
        as_needed,   // 既定と違うものと、書いてあったもの(メタファイルを短く保つ)
        all,         // すべて(書いて読み直せば同じ値になる。エディタの元に戻すの状態など)
    };

    // アセットのメタファイル(<元ファイル>.nmeta。ne_cook が読み書きし、エディタが作る)
    //
    //     # ne asset meta
    //     guid = 3f2a9c0e5b7d4e1f8a6b2c3d4e5f6071
    //     type = model
    //     scale = 1
    //     optimize = true
    //
    // 「キー = 値」の行の並び。# から始まる行はコメント。キーの順序は保持する。
    // editor. で始まるキーはエディタだけが使う値(ne_cook は使わず、変えても変換し直さない。without_editor_keys())。
    class meta_file
    {
    public:
        static result<meta_file> parse( std::string_view text );
        // ファイルから読む(読めない・書き間違いはパスを付けたエラー)
        static result<meta_file> load( const std::filesystem::path& path );
        std::string serialize() const;

        guid id() const noexcept { return m_id; }
        void set_id( guid value ) noexcept { m_id = value; }

        const std::string& type() const noexcept { return m_type; }
        void set_type( std::string value ) { m_type = std::move( value ); }

        // 変換の設定の値(キーが無ければ fallback)
        std::string_view get( std::string_view key, std::string_view fallback = {} ) const;
        float get_float( std::string_view key, float fallback ) const;
        bool get_bool( std::string_view key, bool fallback ) const;

        // キーが無ければ値を追加する(追加したら true)
        bool set_default( std::string_view key, std::string_view value );
        // 値を変える(キーが無ければ追加する)
        void set( std::string_view key, std::string_view value );

        static bool is_editor_key( std::string_view key ) noexcept { return key.starts_with( "editor." ); }
        // エディタだけが使うキーを除いたコピー(ne_cook が変換し直すかを決めるのに使う)
        meta_file without_editor_keys() const;

    private:
        guid m_id;
        std::string m_type;
        std::vector<std::pair<std::string, std::string>> m_settings;
    };

    // source のメタファイルのパス(<source>.nmeta)
    std::filesystem::path meta_path_for( const std::filesystem::path& source );
}
