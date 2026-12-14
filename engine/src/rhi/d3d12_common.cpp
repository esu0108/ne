#include "rhi/d3d12_common.h"

namespace ne::rhi
{
    DXGI_FORMAT to_dxgi( format value ) noexcept
    {
        switch( value )
        {
        case format::unknown: return DXGI_FORMAT_UNKNOWN;
        case format::r8g8b8a8_unorm: return DXGI_FORMAT_R8G8B8A8_UNORM;
        case format::r8g8b8a8_unorm_srgb: return DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        case format::b8g8r8a8_unorm: return DXGI_FORMAT_B8G8R8A8_UNORM;
        case format::b8g8r8a8_unorm_srgb: return DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
        case format::r10g10b10a2_unorm: return DXGI_FORMAT_R10G10B10A2_UNORM;
        case format::r16g16b16a16_float: return DXGI_FORMAT_R16G16B16A16_FLOAT;
        case format::r11g11b10_float: return DXGI_FORMAT_R11G11B10_FLOAT;
        case format::r8_unorm: return DXGI_FORMAT_R8_UNORM;
        case format::r16_float: return DXGI_FORMAT_R16_FLOAT;
        case format::r16g16_float: return DXGI_FORMAT_R16G16_FLOAT;
        case format::r32_float: return DXGI_FORMAT_R32_FLOAT;
        case format::d32_float: return DXGI_FORMAT_D32_FLOAT;
        case format::bc5_unorm: return DXGI_FORMAT_BC5_UNORM;
        case format::bc7_unorm: return DXGI_FORMAT_BC7_UNORM;
        case format::bc7_unorm_srgb: return DXGI_FORMAT_BC7_UNORM_SRGB;
        case format::bc6h_ufloat: return DXGI_FORMAT_BC6H_UF16;
        }
        return DXGI_FORMAT_UNKNOWN;
    }

    DXGI_FORMAT strip_srgb( DXGI_FORMAT value ) noexcept
    {
        switch( value )
        {
        case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: return DXGI_FORMAT_R8G8B8A8_UNORM;
        case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: return DXGI_FORMAT_B8G8R8A8_UNORM;
        default: return value;
        }
    }

    D3D12_RESOURCE_DESC make_buffer_desc( u64 size, D3D12_RESOURCE_FLAGS flags ) noexcept
    {
        D3D12_RESOURCE_DESC desc = {};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = size;
        desc.Height = 1;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = DXGI_FORMAT_UNKNOWN;
        desc.SampleDesc = { 1, 0 };
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        desc.Flags = flags;
        return desc;
    }

    D3D12_RESOURCE_ALLOCATION_INFO allocation_info( ID3D12Device* device, const D3D12_RESOURCE_DESC& desc )
    {
#if defined( _MSC_VER ) || !defined( _WIN32 )
        return device->GetResourceAllocationInfo( 0, 1, &desc );
#else
        D3D12_RESOURCE_ALLOCATION_INFO info;   // MinGW の d3d12.h は構造体を引数で返す
        device->GetResourceAllocationInfo( &info, 0, 1, &desc );
        return info;
#endif
    }
}
