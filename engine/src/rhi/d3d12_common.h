#pragma once

// D3D12 / DXGI のヘッダーをまとめて読み込む内部ヘッダー。公開ヘッダーからは読み込まない。
// d3d12.h は Agility SDK のもの(CMake でインクルードパスの先頭に置いている)。

#include <windows.h>

#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <dxgi1_6.h>

#include "ne/core/result.h"
#include "ne/core/utf8.h"
#include "ne/rhi/types.h"
#include "rhi/com_ptr.h"

#include <format>
#include <string>
#include <string_view>

namespace ne::rhi
{
    // HRESULT を ne::error に変換する
    inline ne::error hresult_error( HRESULT hr, std::string_view what )
    {
        return make_error( std::format( "{} に失敗しました (HRESULT 0x{:08X})", what, static_cast<unsigned long>( hr ) ),
                           static_cast<i32>( hr ) );
    }

    inline void set_debug_name( ID3D12Object* object, std::string_view name )
    {
        if( object && !name.empty() )
        {
            object->SetName( utf8_to_wide( name ).c_str() );
        }
    }

    DXGI_FORMAT to_dxgi( format value ) noexcept;

    // sRGB フォーマットを、対応する非 sRGB フォーマットに変換する(flip モデルのスワップチェーン用)
    DXGI_FORMAT strip_srgb( DXGI_FORMAT value ) noexcept;

    // バッファのリソースの定義(大きさと用途のマーク)。作成・転送元・メモリの要件で共通
    D3D12_RESOURCE_DESC make_buffer_desc( u64 size, D3D12_RESOURCE_FLAGS flags ) noexcept;

    // リソースを置くのに要る大きさと揃え方(MinGW の d3d12.h との呼び方の違いを吸収する)
    D3D12_RESOURCE_ALLOCATION_INFO allocation_info( ID3D12Device* device, const D3D12_RESOURCE_DESC& desc );
}
