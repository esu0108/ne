#pragma once

// gpu_scene とその部品が使う、GPU のバッファの小さなツール(engine/src/render の中だけで読む)

#include "ne/core/log.h"
#include "ne/rhi/device.h"
#include "ne/rhi/unique_handle.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace ne::render::detail
{
    template <class T>
    std::span<const std::byte> as_bytes( const std::vector<T>& values, std::size_t first = 0, std::size_t count = SIZE_MAX )
    {
        count = std::min( count, values.size() - first );
        return std::span<const std::byte>( reinterpret_cast<const std::byte*>( values.data() + first ), count * sizeof( T ) );
    }

    // size バイト以上のバッファを用意する(足りなければ 2 倍ずつ大きくして作り直す)。作り直したら true。
    // 作れなければ buffer を空にして false(前の小さいバッファに書き込まないように。呼ぶ側は buffer の有無で確認する)
    inline bool ensure_buffer( rhi::device& device, rhi::unique_buffer& buffer, u64& capacity, u64 size, std::string_view name,
                               rhi::buffer_usage usage = rhi::buffer_usage::shader_resource )
    {
        size = std::max<u64>( size, 64 );
        if( buffer && size <= capacity )
        {
            return false;
        }
        u64 new_capacity = std::max<u64>( capacity, 256 );
        while( new_capacity < size )
        {
            new_capacity *= 2;
        }

        rhi::buffer_desc desc;
        desc.size = new_capacity;
        desc.usage = usage;
        desc.memory = rhi::memory_type::gpu;
        desc.debug_name = name;
        auto created = device.create_buffer( desc );
        if( !created )
        {
            log_error( "バッファ {} を作成できません: {}", name, created.error().message );
            buffer = {};   // 前のものは、使用中のフレームが終わってから解放される
            capacity = 0;
            return false;
        }
        buffer = rhi::unique_buffer( device, created.value() );   // 前のものは、使用中のフレームが終わってから解放される
        capacity = new_capacity;
        return true;
    }
}
