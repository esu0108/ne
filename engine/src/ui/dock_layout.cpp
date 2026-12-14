#include "ne/ui/dock.h"

#include <algorithm>
#include <charconv>
#include <format>

namespace ne::ui
{
    namespace
    {
        bool vertical_side( dock_side side ) noexcept
        {
            return side == dock_side::top || side == dock_side::bottom;
        }

        bool first_side( dock_side side ) noexcept
        {
            return side == dock_side::left || side == dock_side::top;
        }

        // 保存の文字列を語に分ける("(" と ")" は 1 語)
        class tokenizer
        {
        public:
            explicit tokenizer( std::string_view text ) : m_text( text ) {}

            std::string_view next() noexcept
            {
                while( m_at < m_text.size() && ( m_text[ m_at ] == ' ' || m_text[ m_at ] == '\t' || m_text[ m_at ] == '\n' || m_text[ m_at ] == '\r' ) )
                {
                    ++m_at;
                }
                if( m_at >= m_text.size() )
                {
                    return {};
                }
                if( m_text[ m_at ] == '(' || m_text[ m_at ] == ')' )
                {
                    return m_text.substr( m_at++, 1 );
                }
                const std::size_t begin = m_at;
                while( m_at < m_text.size() && m_text[ m_at ] != ' ' && m_text[ m_at ] != '(' && m_text[ m_at ] != ')' &&
                       m_text[ m_at ] != '\t' && m_text[ m_at ] != '\n' && m_text[ m_at ] != '\r' )
                {
                    ++m_at;
                }
                return m_text.substr( begin, m_at - begin );
            }

            std::string_view peek() noexcept
            {
                const std::size_t at = m_at;
                const std::string_view token = next();
                m_at = at;
                return token;
            }

        private:
            std::string_view m_text;
            std::size_t m_at = 0;
        };

        template <class T>
        bool parse_number( std::string_view text, T& value ) noexcept
        {
            const auto [ end, error ] = std::from_chars( text.data(), text.data() + text.size(), value );
            return error == std::errc() && end == text.data() + text.size();
        }
    }

    bool dock_layout::valid_name( std::string_view panel ) noexcept
    {
        return !panel.empty() && std::ranges::all_of( panel, []( char c ) {
            return ( c >= 'a' && c <= 'z' ) || ( c >= '0' && c <= '9' ) || c == '_' || c == '.' || c == '-';
        } );
    }

    dock_layout::node_id dock_layout::allocate( dock_node n )
    {
        if( !m_free.empty() )
        {
            const node_id id = m_free.back();
            m_free.pop_back();
            m_nodes[ id ] = std::move( n );
            m_alive[ id ] = 1;
            return id;
        }
        m_nodes.push_back( std::move( n ) );
        m_alive.push_back( 1 );
        return static_cast<node_id>( m_nodes.size() - 1 );
    }

    void dock_layout::release( node_id id ) noexcept
    {
        m_nodes[ id ] = {};
        m_alive[ id ] = 0;
        m_free.push_back( id );
    }

    void dock_layout::replace_child( node_id parent, node_id from, node_id to ) noexcept
    {
        if( parent == none )
        {
            m_root = to;
        }
        else if( m_nodes[ parent ].first == from )
        {
            m_nodes[ parent ].first = to;
        }
        else
        {
            m_nodes[ parent ].second = to;
        }
        if( to != none )
        {
            m_nodes[ to ].parent = parent;
        }
    }

    dock_layout::node_id dock_layout::group_of( std::string_view panel ) const noexcept
    {
        for( node_id id = 0; id < m_nodes.size(); ++id )
        {
            if( m_alive[ id ] && m_nodes[ id ].kind == node_kind::tabs && std::ranges::find( m_nodes[ id ].panels, panel ) != m_nodes[ id ].panels.end() )
            {
                return id;
            }
        }
        return none;
    }

    void dock_layout::collect( node_id id, std::vector<node_id>& out ) const
    {
        if( id == none )
        {
            return;
        }
        const dock_node& n = m_nodes[ id ];
        if( n.kind == node_kind::tabs )
        {
            out.push_back( id );
            return;
        }
        collect( n.first, out );
        collect( n.second, out );
    }

    std::vector<dock_layout::node_id> dock_layout::groups() const
    {
        std::vector<node_id> out;
        collect( m_root, out );
        return out;
    }

    std::vector<std::string> dock_layout::panels() const
    {
        std::vector<std::string> out;
        for( const node_id g : groups() )
        {
            out.insert( out.end(), m_nodes[ g ].panels.begin(), m_nodes[ g ].panels.end() );
        }
        return out;
    }

    std::string_view dock_layout::active_panel( node_id group ) const noexcept
    {
        if( !alive( group ) || m_nodes[ group ].kind != node_kind::tabs || m_nodes[ group ].panels.empty() )
        {
            return {};
        }
        const dock_node& n = m_nodes[ group ];
        return n.panels[ std::min<std::size_t>( n.active, n.panels.size() - 1 ) ];
    }

    bool dock_layout::is_active( std::string_view panel ) const noexcept
    {
        const node_id group = group_of( panel );
        return group != none && active_panel( group ) == panel;
    }

    std::string dock_layout::first_panel( node_id id ) const
    {
        while( id != none && m_nodes[ id ].kind == node_kind::split )
        {
            id = m_nodes[ id ].first;
        }
        return id != none && !m_nodes[ id ].panels.empty() ? m_nodes[ id ].panels.front() : std::string();
    }

    bool dock_layout::dock( std::string_view panel, node_id target, dock_side side, float share )
    {
        if( !valid_name( panel ) || ( target != none && ( !alive( target ) || ( side == dock_side::center && m_nodes[ target ].kind != node_kind::tabs ) ) ) )
        {
            return false;
        }
        if( side == dock_side::center && target != none )
        {
            return insert_tab( panel, target, m_nodes[ target ].panels.size() );
        }
        const node_id own = group_of( panel );
        if( own != none )
        {
            if( own == target && m_nodes[ own ].panels.size() == 1 )
            {
                return true;   // 自分 1 つだけの集まりの端: そのまま
            }
            // 外すと畳む分割(own の親)が target なら、代わりに兄弟の部分木の隣に入れる
            const node_id parent = m_nodes[ own ].parent;
            if( target != none && target == parent && m_nodes[ own ].panels.size() == 1 )
            {
                target = m_nodes[ parent ].first == own ? m_nodes[ parent ].second : m_nodes[ parent ].first;
            }
            remove( panel );   // target は外す集まりでも畳む分割でもないので生きている
        }
        const node_id added = allocate( { .kind = node_kind::tabs, .panels = { std::string( panel ) } } );
        if( m_root == none )
        {
            m_root = added;
            return true;
        }
        if( side == dock_side::center )   // 全体の真ん中: 最初の集まりにタブとして
        {
            release( added );
            return insert_tab( panel, groups().front(), m_nodes[ groups().front() ].panels.size() );
        }
        const node_id neighbor = target == none ? m_root : target;
        const node_id parent = m_nodes[ neighbor ].parent;
        const bool added_first = first_side( side );
        const float ratio = std::clamp( added_first ? share : 1.0f - share, min_ratio, max_ratio );
        const node_id split = allocate( { .kind = node_kind::split,
                                          .parent = parent,
                                          .vertical = vertical_side( side ),
                                          .ratio = ratio,
                                          .first = added_first ? added : neighbor,
                                          .second = added_first ? neighbor : added } );
        replace_child( parent, neighbor, split );
        m_nodes[ added ].parent = split;
        m_nodes[ neighbor ].parent = split;
        return true;
    }

    bool dock_layout::insert_tab( std::string_view panel, node_id group, std::size_t index )
    {
        if( !valid_name( panel ) || !alive( group ) || m_nodes[ group ].kind != node_kind::tabs )
        {
            return false;
        }
        const node_id own = group_of( panel );
        if( own == group )   // 並べ替え
        {
            std::vector<std::string>& names = m_nodes[ group ].panels;
            const auto found = std::ranges::find( names, panel );
            const std::size_t from = static_cast<std::size_t>( found - names.begin() );
            std::string moved = std::move( *found );
            names.erase( found );
            const std::size_t to = std::min( index > from ? index - 1 : index, names.size() );
            names.insert( names.begin() + static_cast<std::ptrdiff_t>( to ), std::move( moved ) );
            m_nodes[ group ].active = static_cast<u32>( to );
            return true;
        }
        if( own != none )
        {
            remove( panel );   // group は外す集まりではないので生きている
        }
        std::vector<std::string>& names = m_nodes[ group ].panels;
        const std::size_t to = std::min( index, names.size() );
        names.insert( names.begin() + static_cast<std::ptrdiff_t>( to ), std::string( panel ) );
        m_nodes[ group ].active = static_cast<u32>( to );
        return true;
    }

    std::optional<dock_layout::placement> dock_layout::remove( std::string_view panel )
    {
        const node_id group = group_of( panel );
        if( group == none )
        {
            return std::nullopt;
        }
        dock_node& g = m_nodes[ group ];
        const auto found = std::ranges::find( g.panels, panel );
        const std::size_t index = static_cast<std::size_t>( found - g.panels.begin() );
        g.panels.erase( found );
        if( !g.panels.empty() )
        {
            if( g.active > index || g.active >= g.panels.size() )
            {
                g.active = g.active > 0 ? g.active - 1 : 0;
            }
            return placement{ .neighbor = g.panels[ std::min( index, g.panels.size() - 1 ) ], .side = dock_side::center };
        }
        // 集まりが空になった: 分割を畳む(兄弟が親の場所に入る)
        const node_id parent = g.parent;
        release( group );
        if( parent == none )
        {
            m_root = none;
            return std::nullopt;
        }
        const dock_node& split = m_nodes[ parent ];
        const bool was_first = split.first == group;
        const node_id sibling = was_first ? split.second : split.first;
        u32 depth = 0;
        node_id leaf = sibling;
        while( m_nodes[ leaf ].kind == node_kind::split )
        {
            leaf = m_nodes[ leaf ].first;
            ++depth;
        }
        const placement back{ .neighbor = first_panel( sibling ),
                              .side = split.vertical ? ( was_first ? dock_side::top : dock_side::bottom )
                                                     : ( was_first ? dock_side::left : dock_side::right ),
                              .share = was_first ? split.ratio : 1.0f - split.ratio,
                              .depth = depth };
        replace_child( split.parent, parent, sibling );
        release( parent );
        return back;
    }

    dock_layout::node_id dock_layout::beside( const placement& where ) const noexcept
    {
        node_id id = group_of( where.neighbor );
        for( u32 i = 0; i < where.depth && id != none && m_nodes[ id ].parent != none; ++i )
        {
            id = m_nodes[ id ].parent;
        }
        return id;
    }

    void dock_layout::activate( std::string_view panel )
    {
        const node_id group = group_of( panel );
        if( group != none )
        {
            const std::vector<std::string>& names = m_nodes[ group ].panels;
            m_nodes[ group ].active = static_cast<u32>( std::ranges::find( names, panel ) - names.begin() );
        }
    }

    void dock_layout::set_ratio( node_id split, float ratio )
    {
        if( alive( split ) && m_nodes[ split ].kind == node_kind::split )
        {
            m_nodes[ split ].ratio = std::clamp( ratio, min_ratio, max_ratio );
        }
    }

    void dock_layout::save_node( node_id id, std::string& out ) const
    {
        const dock_node& n = m_nodes[ id ];
        if( n.kind == node_kind::tabs )
        {
            out += std::format( "(tabs {}", n.active );
            for( const std::string& p : n.panels )
            {
                out += ' ';
                out += p;
            }
            out += ')';
            return;
        }
        out += std::format( "(split {} {:.4f} ", n.vertical ? 'v' : 'h', n.ratio );
        save_node( n.first, out );
        out += ' ';
        save_node( n.second, out );
        out += ')';
    }

    std::string dock_layout::save() const
    {
        std::string out;
        if( m_root != none )
        {
            save_node( m_root, out );
        }
        return out;
    }

    result<dock_layout> dock_layout::load( std::string_view text )
    {
        dock_layout layout;
        tokenizer tokens( text );
        if( tokens.peek().empty() )
        {
            return layout;   // 空の配置
        }
        std::vector<std::string> seen;
        // 再帰で読む(深さは保存したものなら浅い。壊れた文字列でも止まるように上限を置く)
        const auto read = [ & ]( auto& self, node_id parent, int depth ) -> result<node_id> {
            if( depth > 64 || tokens.next() != "(" )
            {
                return make_error( "ドッキングの配置: ( がありません" );
            }
            const std::string_view kind = tokens.next();
            if( kind == "tabs" )
            {
                dock_node n{ .kind = node_kind::tabs, .parent = parent };
                if( !parse_number( tokens.next(), n.active ) )
                {
                    return make_error( "ドッキングの配置: タブの番号が読めません" );
                }
                for( std::string_view token = tokens.next(); token != ")"; token = tokens.next() )
                {
                    if( token.empty() || token == "(" || !valid_name( token ) || std::ranges::find( seen, token ) != seen.end() )
                    {
                        return make_error( std::format( "ドッキングの配置: パネルの名前が正しくないか重なっています: {}", token ) );
                    }
                    seen.emplace_back( token );
                    n.panels.emplace_back( token );
                }
                if( n.panels.empty() )
                {
                    return make_error( "ドッキングの配置: 空のタブの集まり" );
                }
                n.active = std::min<u32>( n.active, static_cast<u32>( n.panels.size() - 1 ) );
                return layout.allocate( std::move( n ) );
            }
            if( kind == "split" )
            {
                const std::string_view axis = tokens.next();
                float ratio = 0.5f;
                if( ( axis != "h" && axis != "v" ) || !parse_number( tokens.next(), ratio ) || !( ratio >= 0.0f && ratio <= 1.0f ) )
                {
                    return make_error( "ドッキングの配置: 分割の向きか割合が読めません" );
                }
                const node_id id = layout.allocate( { .kind = node_kind::split,
                                                      .parent = parent,
                                                      .vertical = axis == "v",
                                                      .ratio = std::clamp( ratio, min_ratio, max_ratio ) } );
                auto first = self( self, id, depth + 1 );
                if( !first )
                {
                    return first.error();
                }
                auto second = self( self, id, depth + 1 );
                if( !second )
                {
                    return second.error();
                }
                layout.m_nodes[ id ].first = first.value();
                layout.m_nodes[ id ].second = second.value();
                if( tokens.next() != ")" )
                {
                    return make_error( "ドッキングの配置: ) がありません" );
                }
                return id;
            }
            return make_error( std::format( "ドッキングの配置: 知らない節: {}", kind ) );
        };
        auto top = read( read, none, 0 );
        if( !top )
        {
            return top.error();
        }
        if( !tokens.next().empty() )
        {
            return make_error( "ドッキングの配置: 後ろに余計なものがあります" );
        }
        layout.m_root = top.value();
        return layout;
    }
}
