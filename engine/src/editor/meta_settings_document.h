#pragma once

// 元ファイルの隣のメタファイル(.nmeta)の変換の設定を直すタブの共通(モデル・音の対象が派生する)。元ファイルは変えない。
//
// - 設定と保存した設定、元に戻す(設定を文字にコピーする snapshot_history)。直すと ● が付く
// - 開く: 派生は中身を作り終えたらコンストラクターで load_meta() を呼ぶ(読んで、元に戻すを始める)。読めない値は既定で始め、
//   理由を meta_problem() に出す(保存はできない)。id() はメタファイルの GUID(読めなければ無効)
// - 保存: メタファイルを読み直して設定のキーだけ書き換え(ほかのキーと GUID はそのまま)、変換を頼み、after_save( 頼めたか ) を呼ぶ
// - 設定が替わったら(set_settings()・元に戻す・やり直す・revert())settings_changed() を呼ぶ(派生はフィールドにコピーする)
//
// format は設定とメタファイル・元に戻すの文字の行き来(cook の read_*_settings() など)

#include "ne/asset/meta_file.h"
#include "ne/core/file.h"
#include "ne/core/guid.h"

#include "edit_history.h"
#include "editor_document.h"

#include <filesystem>
#include <string>
#include <string_view>
#include <utility>

namespace ne::editor
{
    template<typename Settings>
    struct meta_settings_format
    {
        result<Settings> ( *read )( const asset::meta_file& meta ) = nullptr;
        void ( *write )( asset::meta_file& meta, const Settings& settings ) = nullptr;
        std::string ( *state )( const Settings& settings ) = nullptr;     // 元に戻すの状態(文字)
        Settings ( *from_state )( std::string_view state ) = nullptr;
    };

    template<typename Settings>
    class meta_settings_document : public file_document
    {
    public:
        bool modified() const override { return m_settings != m_saved; }
        bool can_save() const override { return modified() && m_meta_problem.empty(); }
        result<void> save() override;
        bool can_revert() const override { return true; }
        void revert() override;   // メタファイルから読み直す
        edit_history& history() override { return m_history; }

        const Settings& settings() const noexcept { return m_settings; }
        void set_settings( const Settings& next, std::string_view undo_name );
        const std::string& meta_problem() const noexcept { return m_meta_problem; }   // メタファイルの値が読めない(保存できない)

    protected:
        meta_settings_document( std::filesystem::path path, meta_settings_format<Settings> format, cook_request saved )
            : file_document( std::move( path ) ),
              m_format( format ),
              m_cook( std::move( saved ) ),
              m_history( [ this ] { return m_format.state( m_settings ); },
                         [ this ]( std::string_view state ) {
                             m_settings = m_format.from_state( state );
                             settings_changed();
                         } )
        {
        }

        void load_meta();
        const guid& id() const noexcept { return m_id; }

        virtual void settings_changed() = 0;
        virtual void after_save( bool cooking ) { (void)cooking; }

    private:
        void read_meta();

        meta_settings_format<Settings> m_format;
        cook_request m_cook;
        guid m_id;
        Settings m_settings{};
        Settings m_saved{};
        std::string m_meta_problem;
        snapshot_history m_history;
    };

    template<typename Settings>
    void meta_settings_document<Settings>::read_meta()
    {
        auto meta = asset::meta_file::load( asset::meta_path_for( file() ) );
        m_id = meta ? meta->id() : guid{};
        auto read = meta ? m_format.read( meta.value() ) : result<Settings>( meta.error() );
        if( !read )
        {
            m_meta_problem = read.error().message;   // 読めない値は既定で始める(保存はできない)
            m_settings = m_saved = {};
            return;
        }
        m_meta_problem.clear();
        m_settings = m_saved = read.value();
    }

    template<typename Settings>
    void meta_settings_document<Settings>::load_meta()
    {
        read_meta();
        m_history.reset();
    }

    template<typename Settings>
    result<void> meta_settings_document<Settings>::save()
    {
        const std::filesystem::path meta_path = asset::meta_path_for( file() );
        auto meta = asset::meta_file::load( meta_path );   // ほかのキーと GUID はそのまま
        if( !meta )
        {
            return meta.error();
        }
        m_format.write( meta.value(), m_settings );
        if( auto written = write_file_atomically( meta_path, meta->serialize() ); !written )
        {
            return written;
        }
        m_saved = m_settings;
        m_history.mark_saved();
        after_save( m_cook && m_cook( file() ) );   // 変換し直す
        return {};
    }

    template<typename Settings>
    void meta_settings_document<Settings>::revert()
    {
        load_meta();
        settings_changed();
    }

    template<typename Settings>
    void meta_settings_document<Settings>::set_settings( const Settings& next, std::string_view undo_name )
    {
        if( next == m_settings )
        {
            return;
        }
        m_settings = next;
        m_history.changed( undo_name );
        settings_changed();
    }
}
