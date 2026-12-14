#include "ne/audio/sound.h"

#include "ne/asset/sound_file.h"

#include <algorithm>
#include <cstring>

namespace ne::audio
{
    result<sound> sound::load( std::vector<std::byte> file_bytes, const guid& asset_id )
    {
        auto view = asset::sound_file_view::open( file_bytes );
        if( !view )
        {
            return view.error();
        }
        if( view->asset_guid() != asset_id )
        {
            return make_error( "ファイル内の GUID がマニフェストと一致しません" );
        }
        const asset::sound_format::sound_info& info = view->info();
        sound value;
        value.id = asset_id;
        value.format = info.format;
        value.sample_rate = info.sample_rate;
        value.channels = info.channels;
        value.frame_count = info.frame_count;
        value.loop_start = info.loop_start;
        value.loop_end = info.loop_end;
        if( value.streamed() )
        {
            value.encoded = view->encoded();   // file の中を指す(vector を移しても指す先は変わらない)
        }
        else
        {
            value.samples = view->samples();
        }
        value.file = std::move( file_bytes );
        return value;
    }

    sound make_pcm_sound( u32 sample_rate, u32 channels, std::span<const i16> samples, u64 loop_start, u64 loop_end )
    {
        sound value;
        value.sample_rate = sample_rate;
        value.channels = std::max( channels, 1u );
        value.frame_count = samples.size() / value.channels;
        value.loop_end = loop_end != 0 ? std::min( loop_end, value.frame_count ) : value.frame_count;
        value.loop_start = std::min( loop_start, value.loop_end > 0 ? value.loop_end - 1 : 0 );
        value.file.resize( value.frame_count * value.channels * sizeof( i16 ) );
        std::memcpy( value.file.data(), samples.data(), value.file.size() );
        value.samples = { reinterpret_cast<const i16*>( value.file.data() ), static_cast<std::size_t>( value.frame_count * value.channels ) };
        return value;
    }

    u64 advance_position( const sound& s, u64 start, u64 advanced, bool loop ) noexcept
    {
        const u64 position = std::min( start, s.frame_count ) + advanced;
        if( !loop )
        {
            return std::min( position, s.frame_count );
        }
        if( position < s.loop_end || s.loop_end <= s.loop_start )
        {
            return position;
        }
        return s.loop_start + ( position - s.loop_end ) % ( s.loop_end - s.loop_start );
    }
}
