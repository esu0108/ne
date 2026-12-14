#pragma once

// 変更検出・識別用のハッシュ(FNV-1a など。暗号用途ではない)。

#include "ne/core/types.h"

#include <cstddef>
#include <cstring>
#include <span>
#include <string_view>

namespace ne
{
    // FNV-1a 64bit。変更検出や識別用(暗号用途ではない)
    class fnv1a64
    {
    public:
        static constexpr u64 offset_basis = 0xcbf29ce484222325ull;
        static constexpr u64 prime = 0x100000001b3ull;

        constexpr fnv1a64& update( std::span<const std::byte> data ) noexcept
        {
            for( std::byte b : data )
            {
                m_value ^= static_cast<u64>( b );
                m_value *= prime;
            }
            return *this;
        }

        constexpr fnv1a64& update( std::string_view text ) noexcept
        {
            for( char c : text )
            {
                m_value ^= static_cast<u64>( static_cast<unsigned char>( c ) );
                m_value *= prime;
            }
            return *this;
        }

        constexpr fnv1a64& update( u64 raw ) noexcept
        {
            for( u32 i = 0; i < 8; ++i )
            {
                m_value ^= ( raw >> ( i * 8 ) ) & 0xFF;
                m_value *= prime;
            }
            return *this;
        }

        constexpr u64 value() const noexcept { return m_value; }

    private:
        u64 m_value = offset_basis;
    };

    // 大きなデータの中身のハッシュ(8 バイトずつ混ぜる。FNV-1a より速い。変更検出用)
    inline u64 hash_bytes( std::span<const std::byte> data ) noexcept
    {
        constexpr u64 multiplier = 0x9E3779B97F4A7C15ull;
        u64 h = fnv1a64::offset_basis ^ ( static_cast<u64>( data.size() ) * multiplier );
        std::size_t i = 0;
        for( ; i + 8 <= data.size(); i += 8 )
        {
            u64 word;
            std::memcpy( &word, data.data() + i, 8 );
            h = ( h ^ word ) * multiplier;
            h ^= h >> 29;
        }
        for( ; i < data.size(); ++i )
        {
            h = ( h ^ static_cast<u64>( data[ i ] ) ) * fnv1a64::prime;
        }
        return h ^ ( h >> 32 );
    }
}
