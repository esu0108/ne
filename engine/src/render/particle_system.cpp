#include "ne/render/particles.h"

#include "ne/core/log.h"
#include "ne/core/math.h"

#include "interop/particles.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <optional>
#include <string_view>
#include <vector>

namespace ne::render
{
    namespace
    {
        // プールの中の区画 [first, first + count)
        struct pool_range
        {
            u32 first = 0;
            u32 count = 0;
        };

        // 区画を貸し、返されたら隣と合わせる(先頭から最初に入る所)
        class range_allocator
        {
        public:
            void reset( u32 total )
            {
                m_size = total;
                m_free.clear();
                if( total > 0 )
                {
                    m_free.push_back( { 0, total } );
                }
            }

            std::optional<u32> allocate( u32 count )
            {
                for( auto it = m_free.begin(); it != m_free.end(); ++it )
                {
                    if( it->count >= count )
                    {
                        const u32 first = it->first;
                        it->first += count;
                        it->count -= count;
                        if( it->count == 0 )
                        {
                            m_free.erase( it );
                        }
                        return first;
                    }
                }
                return std::nullopt;
            }

            void release( pool_range range )
            {
                const auto at = std::lower_bound( m_free.begin(), m_free.end(), range.first,
                                                  []( const pool_range& r, u32 first ) { return r.first < first; } );
                const auto inserted = m_free.insert( at, range );
                const auto next = inserted + 1;
                if( next != m_free.end() && inserted->first + inserted->count == next->first )
                {
                    inserted->count += next->count;
                    m_free.erase( next );
                }
                if( inserted != m_free.begin() )
                {
                    const auto previous = inserted - 1;
                    if( previous->first + previous->count == inserted->first )
                    {
                        previous->count += inserted->count;
                        m_free.erase( inserted );
                    }
                }
            }

            u32 size() const noexcept { return m_size; }

        private:
            u32 m_size = 0;
            std::vector<pool_range> m_free;   // first の順
        };

        // 区画を持つエミッター(表の並び: 加算が先)
        struct emitter_state
        {
            u64 id = 0;
            pool_range range;
            u32 counter = 0;         // カウンタの行(エミッターが消えるまで変わらない。表の並びが変わっても空きの数を保つ)
            particle_blend blend = particle_blend::additive;
            bool allocated = false;  // range.first を借りた
            bool fresh = true;       // 区画を作り直した(更新のパスが動くまで、全部を空きにするマークを付ける)
        };

        u32 shader_shape( particle_shape shape ) noexcept
        {
            switch( shape )
            {
            case particle_shape::point: return shader::particle_shape_point;
            case particle_shape::sphere: return shader::particle_shape_sphere;
            case particle_shape::cone: return shader::particle_shape_cone;
            case particle_shape::box: break;
            }
            return shader::particle_shape_box;
        }

        // ローカル → ワールドの逆(潰れた行列なら単位行列)
        glm::mat4 safe_inverse( const glm::mat4& world )
        {
            return std::abs( glm::determinant( glm::mat3( world ) ) ) > 1e-12f ? glm::inverse( world ) : glm::mat4( 1.0f );
        }

        // カーブ: count を 1〜max_particle_curve_keys に、times を 0〜1 に収め、time の順に並べる(同じ time は並びの順)
        template <class T>
        particle_curve<T> sanitized( particle_curve<T> curve )
        {
            curve.count = std::clamp( curve.count, 1u, max_particle_curve_keys );
            for( u32 i = 0; i < curve.count; ++i )
            {
                curve.times[ i ] = std::clamp( curve.times[ i ], 0.0f, 1.0f );
            }
            for( u32 i = 1; i < curve.count; ++i )   // 4 つまでの挿入ソート(安定)
            {
                for( u32 j = i; j > 0 && curve.times[ j - 1 ] > curve.times[ j ]; --j )
                {
                    std::swap( curve.times[ j - 1 ], curve.times[ j ] );
                    std::swap( curve.values[ j - 1 ], curve.values[ j ] );
                }
            }
            return curve;
        }

        // 範囲の外の値を整えた設定(GPU は整っていることを前提にする)
        particle_settings sanitized( particle_settings s )
        {
            s.speed_max = std::max( s.speed_max, s.speed_min );
            s.lifetime_max = std::max( s.lifetime_max, s.lifetime_min );
            s.collision_thickness = std::max( s.collision_thickness, 0.0f );
            s.scattering = std::clamp( s.scattering, -0.9f, 0.9f );
            s.emission = std::max( s.emission, 0.0f );
            s.flipbook_columns = std::max( s.flipbook_columns, 1u );
            s.flipbook_rows = std::max( s.flipbook_rows, 1u );
            s.size = sanitized( s.size );
            s.color = sanitized( s.color );
            return s;
        }

        // 表の 1 行
        shader::particle_emitter to_gpu( const particle_emitter_frame& e, const emitter_state& state, u32 seed )
        {
            const particle_settings s = sanitized( e.settings );
            const gpu_texture* texture = s.texture.ready() ? s.texture.get() : nullptr;
            const bool textured = texture != nullptr && texture->bindless != rhi::invalid_bindless_index;
            u32 flags = state.fresh ? shader::particle_flag_reset : 0u;
            flags |= textured ? shader::particle_flag_textured : 0u;
            flags |= s.lit ? shader::particle_flag_lit : 0u;
            flags |= s.blend == particle_blend::alpha ? shader::particle_flag_alpha : 0u;
            flags |= s.flipbook_mode == particle_flipbook_mode::fps ? shader::particle_flag_flipbook_fps : 0u;
            flags |= s.flipbook_mode == particle_flipbook_mode::fps && s.flipbook_random_start ? shader::particle_flag_random_frame : 0u;
            flags |= s.collision != particle_collision::none ? shader::particle_flag_collide : 0u;
            flags |= s.collision == particle_collision::kill ? shader::particle_flag_collision_kill : 0u;
            const bool local = s.space == particle_space::local;
            flags |= local ? shader::particle_flag_local : 0u;
            const glm::mat4 inverse_world = safe_inverse( e.world );
            const auto to_vec4 = []( const std::array<float, max_particle_curve_keys>& v ) { return glm::vec4( v[ 0 ], v[ 1 ], v[ 2 ], v[ 3 ] ); };
            return { .world = math::to_affine_rows( e.world ),
                     .inverse_world = math::to_affine_rows( inverse_world ),
                     .color_values = { s.color.values[ 0 ], s.color.values[ 1 ], s.color.values[ 2 ], s.color.values[ 3 ] },
                     .color_times = to_vec4( s.color.times ),
                     .size_values = to_vec4( s.size.values ),
                     .size_times = to_vec4( s.size.times ),
                     .acceleration = local ? glm::vec3( inverse_world * glm::vec4( s.acceleration, 0.0f ) ) : s.acceleration,   // パーティクルの空間へ
                     .drag = s.drag,
                     .box_size = s.box_size,
                     .shape = shader_shape( s.shape ),
                     .radius = s.radius,
                     .angle = s.angle,
                     .speed_min = s.speed_min,
                     .speed_max = s.speed_max,
                     .lifetime_min = s.lifetime_min,
                     .lifetime_max = s.lifetime_max,
                     .rotation_min = s.rotation_min,
                     .rotation_max = s.rotation_max,
                     .spin_min = s.spin_min,
                     .spin_max = s.spin_max,
                     .color_keys = s.color.count,
                     .size_keys = s.size.count,
                     .first = state.range.first,
                     .capacity = state.range.count,
                     .spawn = std::min( e.spawn, state.range.count ),
                     .seed = seed,
                     .texture = textured ? texture->bindless : shader::invalid_index,
                     .soft_distance = s.soft_distance,
                     .flags = flags,
                     .counter = state.counter,
                     .flipbook_columns = s.flipbook_columns,
                     .flipbook_rows = s.flipbook_rows,
                     .flipbook_fps = s.flipbook_fps,
                     .noise_strength = s.noise_strength,
                     .noise_frequency = s.noise_frequency,
                     .noise_scroll = s.noise_scroll,
                     .bounce = s.bounce,
                     .friction = s.friction,
                     .collision_thickness = s.collision_thickness,
                     .scattering = s.scattering,
                     .emission = s.emission,
                     .sort_offset = 0 };   // アルファは build_table() が入れる
        }

        static_assert( max_particle_curve_keys == shader::particle_curve_keys );

        // プールの新しい大きさ(2 の累乗、1024 以上、at_least 以上)
        u32 grown( u32 needed, u32 at_least ) { return std::max( std::bit_ceil( std::max( needed, 1024u ) ), at_least ); }

        constexpr rhi::buffer_usage storage_usage = rhi::buffer_usage::shader_resource | rhi::buffer_usage::unordered_access;
    }

    struct particle_system::impl
    {
        explicit impl( rhi::device& d ) : device( d ) {}

        // 1 フレームの準備(区画・カウンタの行・表)。更新のパスが要れば true
        bool update( const particle_frame& frame );
        void forget_all();                                                                 // シーンが替わった
        std::vector<const particle_emitter_frame*> order_by_blend( const particle_frame& frame ) const;
        bool match_emitters( std::span<const particle_emitter_frame* const> order );       // 前のフレームと突き合わせる。替わったら true
        bool assign_ranges();                                                              // 新しい区画を借りる(足りなければ大きく・詰め直す)
        void build_table( std::span<const particle_emitter_frame* const> order, u64 frame );

        bool reserve_pool( u32 needed );        // 大きくしたら借りていた区画は無くなる(pool_rebuilt)
        bool reserve_counters( u32 rows );      // 大きくしたら前の中身を新しいバッファへコピーする(更新のパスの始め)
        bool reserve_emitter_table( u32 count );
        u32 take_counter();
        rhi::unique_buffer create_buffer( u64 bytes, rhi::buffer_usage usage, std::string_view name );

        void add_simulate_passes( render_graph& graph, const particle_pipelines& pipelines, const particle_frame& frame, rg_texture depth );
        bool collides() const noexcept;   // 衝突を使うエミッターがある
        rg_particles import( render_graph& graph ) const;

        rhi::device& device;
        range_allocator allocator;
        std::vector<emitter_state> emitters;            // 表の並び
        std::vector<shader::particle_emitter> table;    // 送る表(emitters と同じ並び。次の update() まで変えない)
        u32 additive = 0;                               // 表の先頭からの加算の数
        u32 sort_used = 0;                              // アルファの区間の合計(並べ替えの列)
        u32 sort_length = 0;                            // 並べ替えの列の長さ(0 なら並べ替えない)
        bool sort_warned = false;                       // 並べ替えられないと知らせた
        std::optional<u64> simulated_frame;
        std::optional<u64> generation;
        bool pool_rebuilt = false;

        std::vector<u32> free_counters;   // 返されたカウンタの行
        u32 counter_rows = 0;             // 使ったことのある行の数
        u32 counter_capacity = 0;
        u32 table_capacity = 0;

        rhi::unique_buffer particles;          // shader::particle × プール
        rhi::unique_buffer dead;               // uint × プール
        rhi::unique_buffer alive;              // uint × プール
        rhi::unique_buffer counters;           // particle_counters × カウンタの行
        rhi::unique_buffer previous_counters;  // 大きくする前のカウンタ(次の更新のパスでコピーする)
        u64 previous_counters_size = 0;
        rhi::unique_buffer table_buffer;       // shader::particle_emitter × エミッター
        rhi::unique_buffer commands;           // particle_draw_command × エミッター

        particle_statistics statistics;
    };

    particle_system::particle_system( rhi::device& device ) : m_impl( std::make_unique<impl>( device ) ) {}
    particle_system::~particle_system() = default;

    const particle_statistics& particle_system::statistics() const noexcept
    {
        return m_impl->statistics;
    }

    rg_particles particle_system::add_passes( render_graph& graph, const particle_frame& frame, const particle_pipelines& pipelines, rg_texture depth )
    {
        impl& self = *m_impl;
        if( self.simulated_frame != frame.frame )
        {
            self.simulated_frame = frame.frame;
            if( self.update( frame ) )
            {
                self.add_simulate_passes( graph, pipelines, frame, self.collides() ? depth : rg_texture{} );
            }
        }
        return self.import( graph );
    }

    bool particle_system::impl::update( const particle_frame& frame )
    {
        statistics.simulated_frame = frame.frame;
        if( previous_counters && previous_counters_size == 0 )
        {
            previous_counters = {};   // コピー終えた
        }
        bool changed = false;
        if( generation != frame.generation )
        {
            generation = frame.generation;
            changed = !emitters.empty();
            forget_all();
        }
        const std::vector<const particle_emitter_frame*> order = order_by_blend( frame );
        changed = match_emitters( order ) || changed;
        if( !assign_ranges() || !reserve_counters( counter_rows ) || !reserve_emitter_table( static_cast<u32>( emitters.size() ) ) )
        {
            forget_all();
            table.clear();
            additive = 0;
            return false;
        }
        build_table( order, frame.frame );
        // 止めている間(経過時間 0)は、エミッターが替わった・区画を作り直したときだけ動かす(描くコマンドを作り直す)
        const bool any_fresh = std::ranges::any_of( emitters, []( const emitter_state& state ) { return state.fresh; } );
        return !emitters.empty() && ( frame.delta_time > 0.0f || changed || any_fresh );
    }

    void particle_system::impl::forget_all()
    {
        emitters.clear();
        allocator.reset( allocator.size() );
        free_counters.clear();
        counter_rows = 0;
    }

    // 加算が先(描くコマンドを 2 つの範囲にする)。同じ混ぜ方の中は frame の順。区画の無いもの(上限 0)は除く
    std::vector<const particle_emitter_frame*> particle_system::impl::order_by_blend( const particle_frame& frame ) const
    {
        std::vector<const particle_emitter_frame*> order;
        order.reserve( frame.emitters.size() );
        for( const particle_blend blend : { particle_blend::additive, particle_blend::alpha } )
        {
            for( const particle_emitter_frame& e : frame.emitters )
            {
                if( e.settings.blend == blend && e.settings.capacity > 0 )
                {
                    order.push_back( &e );
                }
            }
        }
        return order;
    }

    // 同じ id・同じ大きさのエミッターは区画とカウンタの行をそのまま使う。消えた・大きさが変わったものは返す
    bool particle_system::impl::match_emitters( std::span<const particle_emitter_frame* const> order )
    {
        std::vector<emitter_state> previous = std::move( emitters );
        std::vector<bool> kept( previous.size(), false );
        emitters.clear();
        emitters.reserve( order.size() );
        bool changed = previous.size() != order.size();   // 並び・混ぜ方が変われば、描くコマンドを作り直す
        for( std::size_t i = 0; i < order.size(); ++i )
        {
            const particle_emitter_frame& e = *order[ i ];
            changed = changed || i >= previous.size() || previous[ i ].id != e.id || previous[ i ].blend != e.settings.blend;
            const auto same = [ & ]( const emitter_state& state ) { return state.id == e.id && state.range.count == e.settings.capacity; };
            const auto found = std::ranges::find_if( previous, same );
            if( found != previous.end() && !kept[ static_cast<std::size_t>( found - previous.begin() ) ] )
            {
                kept[ static_cast<std::size_t>( found - previous.begin() ) ] = true;
                emitters.push_back( *found );
                emitters.back().blend = e.settings.blend;
                continue;
            }
            emitters.push_back( { .id = e.id, .range = { 0, e.settings.capacity }, .counter = take_counter(), .blend = e.settings.blend } );
            changed = true;
        }
        for( std::size_t i = 0; i < previous.size(); ++i )
        {
            if( !kept[ i ] )
            {
                if( previous[ i ].allocated )
                {
                    allocator.release( previous[ i ].range );   // 消えたか、大きさが変わった
                }
                free_counters.push_back( previous[ i ].counter );
            }
        }
        return changed;
    }

    bool particle_system::impl::assign_ranges()
    {
        u32 needed = 0;
        for( const emitter_state& state : emitters )
        {
            needed += state.range.count;
        }
        statistics.capacity = needed;
        pool_rebuilt = false;
        if( !reserve_pool( needed ) )
        {
            return false;
        }
        bool repack = pool_rebuilt;
        for( std::size_t i = 0; !repack && i < emitters.size(); ++i )
        {
            emitter_state& state = emitters[ i ];
            if( !state.allocated )
            {
                const std::optional<u32> first = allocator.allocate( state.range.count );
                repack = !first;
                state.range.first = first.value_or( 0 );
                state.allocated = first.has_value();
                state.fresh = true;
            }
        }
        if( repack )
        {
            // 詰め直す(全部のパーティクルを消す。needed <= 大きさなので必ず入る)
            allocator.reset( allocator.size() );
            for( emitter_state& state : emitters )
            {
                state.range.first = allocator.allocate( state.range.count ).value_or( 0 );
                state.allocated = true;
                state.fresh = true;
            }
        }
        statistics.pool = allocator.size();
        return true;
    }

    void particle_system::impl::build_table( std::span<const particle_emitter_frame* const> order, u64 frame )
    {
        table.clear();
        additive = 0;
        statistics.spawned = 0;
        statistics.resets = 0;
        for( std::size_t i = 0; i < emitters.size(); ++i )
        {
            const emitter_state& state = emitters[ i ];
            const u32 seed = shader::particles::hash( static_cast<u32>( frame ) * 0x9E3779B9u ^ static_cast<u32>( i ) );
            table.push_back( to_gpu( *order[ i ], state, seed ) );
            additive += state.blend == particle_blend::additive ? 1u : 0u;
            statistics.spawned += table.back().spawn;
            statistics.resets += state.fresh ? 1u : 0u;
        }
        statistics.emitters = static_cast<u32>( emitters.size() );

        // アルファの並べ替えの列: 区間を capacity の順に詰める
        sort_used = 0;
        for( std::size_t i = additive; i < table.size(); ++i )
        {
            table[ i ].sort_offset = sort_used;
            sort_used += table[ i ].capacity;
        }
        sort_length = 0;
        if( sort_used == 0 )
        {
            return;
        }
        if( sort_used > shader::particle_sort_max || table.size() > shader::particle_sort_max_rows || allocator.size() > shader::particle_sort_max_pool )
        {
            if( !sort_warned )
            {
                sort_warned = true;
                log_warning( "アルファのパーティクルが多すぎるので並べ替えません(区間の合計 {}、上限 {}。エミッター {}、上限 {})", sort_used,
                             shader::particle_sort_max, table.size(), shader::particle_sort_max_rows );
            }
            return;
        }
        sort_length = std::max( std::bit_ceil( sort_used ), shader::particle_sort_block );
    }

    u32 particle_system::impl::take_counter()
    {
        if( !free_counters.empty() )
        {
            const u32 row = free_counters.back();
            free_counters.pop_back();
            return row;
        }
        return counter_rows++;
    }

    rhi::unique_buffer particle_system::impl::create_buffer( u64 bytes, rhi::buffer_usage usage, std::string_view name )
    {
        auto created = device.create_buffer( { .size = bytes, .usage = usage, .debug_name = name } );
        if( !created )
        {
            log_error( "パーティクルのバッファ {} を作成できません: {}", name, created.error().message );
            return {};
        }
        return rhi::unique_buffer( device, created.value() );
    }

    bool particle_system::impl::reserve_pool( u32 needed )
    {
        if( particles && needed <= allocator.size() )
        {
            return true;
        }
        const u32 size = grown( needed, allocator.size() * 2u );
        rhi::unique_buffer new_particles = create_buffer( u64( size ) * sizeof( shader::particle ), storage_usage, "ne.particles.pool" );
        rhi::unique_buffer new_dead = create_buffer( u64( size ) * 4u, storage_usage, "ne.particles.dead" );
        rhi::unique_buffer new_alive = create_buffer( u64( size ) * 4u, storage_usage, "ne.particles.alive" );
        if( !new_particles || !new_dead || !new_alive )
        {
            return false;
        }
        particles = std::move( new_particles );
        dead = std::move( new_dead );
        alive = std::move( new_alive );
        allocator.reset( size );   // 中身の無い新しいプール: 全部を借り直す
        pool_rebuilt = true;
        return true;
    }

    bool particle_system::impl::reserve_counters( u32 rows )
    {
        if( counters && rows <= counter_capacity )
        {
            return true;
        }
        const u32 capacity = std::max( std::bit_ceil( std::max( rows, 16u ) ), counter_capacity * 2u );
        rhi::unique_buffer created = create_buffer( u64( capacity ) * sizeof( shader::particle_counters ), storage_usage, "ne.particles.counters" );
        if( !created )
        {
            return false;
        }
        if( counters && !previous_counters )
        {
            previous_counters = std::move( counters );   // 空きの数を残す(更新のパスの始めにコピーする)
            previous_counters_size = u64( counter_capacity ) * sizeof( shader::particle_counters );
        }
        else if( counters )
        {
            // 前に大きくした分をまだコピーしていない(更新のパスが動かなかった): 中身は残せないので全部を空きに戻す
            for( emitter_state& state : emitters )
            {
                state.fresh = true;
            }
        }
        counters = std::move( created );
        counter_capacity = capacity;
        return true;
    }

    bool particle_system::impl::reserve_emitter_table( u32 count )
    {
        if( table_buffer && count <= table_capacity )
        {
            return true;
        }
        const u32 capacity = std::max( std::bit_ceil( std::max( count, 16u ) ), table_capacity * 2u );
        rhi::unique_buffer new_table = create_buffer( u64( capacity ) * sizeof( shader::particle_emitter ), storage_usage, "ne.particles.emitters" );
        rhi::unique_buffer new_commands = create_buffer( u64( capacity ) * sizeof( shader::particle_draw_command ),
                                                         storage_usage | rhi::buffer_usage::indirect_argument, "ne.particles.commands" );
        if( !new_table || !new_commands )
        {
            return false;
        }
        table_buffer = std::move( new_table );   // どちらも毎回すべて書き直す
        commands = std::move( new_commands );
        table_capacity = capacity;
        return true;
    }

    bool particle_system::impl::collides() const noexcept
    {
        return std::ranges::any_of( table, []( const shader::particle_emitter& row ) { return ( row.flags & shader::particle_flag_collide ) != 0u; } );
    }

    void particle_system::impl::add_simulate_passes( render_graph& graph, const particle_pipelines& pipelines, const particle_frame& frame,
                                                     rg_texture depth )
    {
        // 表を送る(カウンタを大きくしたフレームは、前の中身もコピーする)
        struct upload_data
        {
            rg_buffer table;
            rg_buffer counters;
            rg_buffer previous_counters;
        };
        const upload_data& upload = graph.add_pass<upload_data>(
            "particles.upload", queue_type::graphics,
            [ & ]( rg_builder& builder, upload_data& d ) {
                d.table = builder.write( graph.import_buffer( "particles.emitters", table_buffer.get() ), rg_access::copy_dest );
                if( previous_counters )
                {
                    d.previous_counters = builder.read( graph.import_buffer( "particles.previous_counters", previous_counters.get() ), rg_access::copy_source );
                    d.counters = builder.write( graph.import_buffer( "particles.counters", counters.get() ), rg_access::copy_dest );
                }
                builder.side_effect();
            },
            [ self = this ]( const upload_data& d, rg_context& context ) {
                context.commands().update_buffer( context.buffer( d.table ), 0, std::as_bytes( std::span( self->table ) ) );
                if( d.previous_counters )
                {
                    context.commands().copy_buffer( context.buffer( d.counters ), 0, context.buffer( d.previous_counters ), 0,
                                                    self->previous_counters_size );
                    self->previous_counters_size = 0;   // コピーした(バッファは次の update() で手放す)
                }
            } );

        // 段: begin・args は表の行ごとに 1 回、simulate・emit はエミッターごとにディスパッチする
        enum class stage : u8
        {
            begin,
            simulate,
            emit,
            args,
        };
        struct stage_data
        {
            rg_buffer table;
            rg_buffer particles;
            rg_buffer dead;
            rg_buffer alive;
            rg_buffer counters;
            rg_buffer commands;
            rg_texture depth;   // simulate: 衝突
        };
        const auto add_stage = [ & ]( std::string_view name, stage kind, rhi::pipeline_handle pipeline ) {
            graph.add_pass<stage_data>(
                name, queue_type::graphics,
                [ & ]( rg_builder& builder, stage_data& d ) {
                    d.table = builder.read( upload.table );
                    d.particles = builder.write( graph.import_buffer( "particles.pool", particles.get() ) );
                    d.dead = builder.write( graph.import_buffer( "particles.dead", dead.get() ) );
                    d.alive = builder.write( graph.import_buffer( "particles.alive", alive.get() ) );
                    d.counters = builder.write( upload.counters ? upload.counters : graph.import_buffer( "particles.counters", counters.get() ) );
                    d.commands = builder.write( graph.import_buffer( "particles.commands", commands.get() ) );
                    if( kind == stage::simulate && depth )
                    {
                        d.depth = builder.read( depth );
                    }
                    builder.side_effect();
                },
                [ self = this, kind, pipeline, delta_time = frame.delta_time, time = frame.time ]( const stage_data& d, rg_context& context ) {
                    const u32 count = static_cast<u32>( self->table.size() );
                    shader::particle_simulate_constants constants{ .emitters = context.bindless( d.table ),
                                                                   .emitter = 0,
                                                                   .emitter_count = count,
                                                                   .delta_time = delta_time,
                                                                   .time = time,
                                                                   .depth = d.depth ? context.bindless( d.depth ) : shader::invalid_index,
                                                                   .padding0 = 0,
                                                                   .padding1 = 0 };
                    const std::array<rhi::unordered_access_view, 5> uavs = {
                        context.uav( d.particles ), context.uav( d.dead ), context.uav( d.alive ), context.uav( d.counters ), context.uav( d.commands ) };
                    rhi::command_context& recorder = context.commands();
                    recorder.set_pipeline( pipeline );
                    recorder.set_unordered_access( uavs );
                    if( kind == stage::begin || kind == stage::args )
                    {
                        recorder.set_constants( constants );
                        recorder.dispatch( rhi::group_count( count, shader::particle_group_size ) );
                        if( kind == stage::begin )
                        {
                            for( emitter_state& state : self->emitters )
                            {
                                state.fresh = false;   // 空きを積み直した(simulate が積む)
                            }
                        }
                        return;
                    }
                    for( u32 i = 0; i < count; ++i )
                    {
                        const shader::particle_emitter& row = self->table[ i ];
                        const u32 threads = kind == stage::simulate ? row.capacity : row.spawn;
                        if( threads == 0 )
                        {
                            continue;
                        }
                        constants.emitter = i;
                        recorder.set_constants( constants );
                        recorder.dispatch( rhi::group_count( threads, shader::particle_group_size ) );
                    }
                } );
        };
        add_stage( "particles.begin", stage::begin, pipelines.begin );
        add_stage( "particles.simulate", stage::simulate, pipelines.simulate );
        add_stage( "particles.emit", stage::emit, pipelines.emit );
        add_stage( "particles.args", stage::args, pipelines.args );
    }

    rg_particles particle_system::impl::import( render_graph& graph ) const
    {
        if( table.empty() || !commands )
        {
            return {};
        }
        return { .emitters = graph.import_buffer( "particles.emitters", table_buffer.get() ),
                 .particles = graph.import_buffer( "particles.pool", particles.get() ),
                 .alive = graph.import_buffer( "particles.alive", alive.get() ),
                 .commands = graph.import_buffer( "particles.commands", commands.get() ),
                 .additive = additive,
                 .alpha = static_cast<u32>( table.size() ) - additive,
                 .counters = graph.import_buffer( "particles.counters", counters.get() ),
                 .sort_length = sort_length,
                 .sort_used = sort_used,
                 .lit = std::ranges::any_of( table, []( const shader::particle_emitter& row ) { return ( row.flags & shader::particle_flag_lit ) != 0u; } ) };
    }
}
