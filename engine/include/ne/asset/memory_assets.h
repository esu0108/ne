#pragma once

// 手元の値をそのままアセットにするストレージ(ファイルから読まない。すぐに ready)。エディタが元ファイルから作った音を試聴するときなど。
//
//   asset::memory_assets<audio::sound> previews;
//   audio::sound_asset s = previews.add( std::move( value ) );   // GUID はストレージの中だけの番号
//   previews.collect();                                          // 参照が無くなったものを捨てる(所有スレッドで時々)
//
// ストレージは、作ったアセットの参照がすべて無くなってから破棄する。

#include "ne/asset/asset.h"
#include "ne/core/guid.h"

#include <utility>

namespace ne::asset
{
    template <class T>
    class memory_assets final : public asset_storage<T>
    {
    public:
        ~memory_assets() { collect(); }

        // value を入れて ready のアセットを返す(入れられなければ空)
        asset<T> add( T loaded )
        {
            const u32 index = this->allocate_slot( guid{ 0x6d656d6f72790000ull, ++m_counter } );   // "memory" と番号
            if( index == asset_storage_base::invalid_index )
            {
                return {};
            }
            asset<T> reference = this->make_reference( index );
            this->set_value( index, std::move( loaded ) );
            return reference;
        }

        // 参照が無くなったアセットを捨てる
        void collect()
        {
            this->asset_storage_base::collect( [ this ]( u32 index ) { this->reset_value( index ); } );
        }

    private:
        u64 m_counter = 0;
    };
}
