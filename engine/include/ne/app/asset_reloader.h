#pragma once

// アセットの読み直し(ホットリロード)のインターフェース。エディタからプレイするときだけある。
//
//   if( app::asset_reloader* r = rt.reloader() )   // 実行ファイルではいつも nullptr
//   {
//       m_watch = app::asset_watch( *r, entry, [ this ] { m_dirty = true; } );
//   }
//   read( app::asset_file( rt.reloader(), entry ) );   // 読むファイル
//
// - 実装(元のファイルの場所を知り、更新の時刻を監視する)はエディタ(ne_editor)にあり、エディタが runtime に差し込む。
//   ゲームの実行ファイルは ne_editor をリンクしないので、読み直しは入らない(差し込むのはエディタのフック runtime::set_reloader() だけ)
// - 読むファイル: asset_reloader があれば元のファイル(エディタで直した、変換していないもの)、無ければ変換済みのファイル(asset_entry::path)
// - changed はゲームスレッドで呼ぶ(エディタのフレームの始め。ゲームの update() の前)

#include "ne/asset/asset_database.h"
#include "ne/core/types.h"

#include <filesystem>
#include <functional>

namespace ne::app
{
    class asset_reloader
    {
    public:
        using changed_function = std::function<void()>;

        virtual ~asset_reloader() = default;

        virtual std::filesystem::path file_of( const asset::asset_entry& entry ) const = 0;   // 今読むファイル(元ファイルを監視するなら元ファイル)
        // 元のファイルが変わったら changed を呼ぶ。返す番号(0 でない)を unwatch() に渡すまで
        virtual u64 watch( const asset::asset_entry& entry, changed_function changed ) = 0;
        virtual void unwatch( u64 id ) noexcept = 0;
    };

    // 読むファイル(reloader が無ければ変換済みのファイル)
    inline std::filesystem::path asset_file( const asset_reloader* reloader, const asset::asset_entry& entry )
    {
        return reloader != nullptr ? reloader->file_of( entry ) : entry.path;
    }

    // 監視を 1 つ持つ(壊すと外す。ムーブできる)
    class asset_watch
    {
    public:
        asset_watch() = default;
        asset_watch( asset_reloader& reloader, const asset::asset_entry& entry, asset_reloader::changed_function changed )
            : m_reloader( &reloader ), m_id( reloader.watch( entry, std::move( changed ) ) )
        {
        }
        ~asset_watch() { reset(); }
        asset_watch( asset_watch&& other ) noexcept : m_reloader( other.m_reloader ), m_id( other.m_id ) { other.m_id = 0; }
        asset_watch& operator=( asset_watch&& other ) noexcept
        {
            if( this != &other )
            {
                reset();
                m_reloader = other.m_reloader;
                m_id = other.m_id;
                other.m_id = 0;
            }
            return *this;
        }
        asset_watch( const asset_watch& ) = delete;
        asset_watch& operator=( const asset_watch& ) = delete;

        bool active() const noexcept { return m_id != 0; }
        void reset() noexcept
        {
            if( m_id != 0 )
            {
                m_reloader->unwatch( m_id );
                m_id = 0;
            }
        }

    private:
        asset_reloader* m_reloader = nullptr;
        u64 m_id = 0;
    };
}
