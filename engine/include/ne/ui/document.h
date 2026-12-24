#pragma once

// ui::document: UI の要素の木(保持型)。レイアウト(CSS の Flexbox と Grid の一部)を求め、draw_list に描き、当たり判定をする。
//
// - 要素(node)は番号と世代の組のハンドル。作る・消す・動かす・スタイルを変えると、その要素と先祖に「変わった」マークが付く。
// - update() はマークの付いた部分木だけを並べ直す。マークが無く、親から渡された大きさの条件も前回と同じ要素は、前の結果をそのまま使う。
// - 文字の要素は ui::text_system で並べ、幅が変わったときだけ並べ直す(中身の大きさを求めるときと、最後の幅の2つを覚える)。
//   シェーピングは要素ごとに覚え(ui::shaped_text)、幅だけ変わったときは折り返しだけやり直す。
// - 状態・クラスが変わると、スタイルシートの規則がそれに依る範囲(自分・子・子孫。style_dependencies)だけスタイルを計算し直す。
// - paint() は木を順にたどって draw_list に図形を足す(要素の順 = 描く順。z-index で兄弟の中の順を変えられる。overflow が hidden / scroll なら切り抜く)。
//   前の paint() の命令を覚えておき、描く中身も置かれ方も変わらない部分木はその命令をコピーする(何も変わらなければすべてコピーする)。
//   切り抜き・変形の中の draw_list へは使い回さずに描く。
//
// スレッド: ゲームスレッドで使う。描画スレッドへは paint() した draw_list を渡す。
// レイアウトは CSS の Flexbox(逆向き・折り返し・align-content を含む)と Grid(grid_template_columns / rows のトラック)。
// 対象外: order、文字の向き。

#include "ne/core/math.h"
#include "ne/core/types.h"
#include "ne/ui/draw_list.h"
#include "ne/ui/style.h"
#include "ne/ui/style_sheet.h"
#include "ne/ui/text.h"

#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ne::ui
{
    class font_library;
    struct text_node;

    // 要素のハンドル(空なら無効)
    struct node
    {
        u32 index = ~0u;
        u32 generation = 0;

        constexpr bool valid() const noexcept { return index != ~0u; }
        constexpr explicit operator bool() const noexcept { return valid(); }
        friend constexpr bool operator==( const node&, const node& ) = default;
    };

    // スクロールバーの描き方(ui::interaction が決める)
    enum class scrollbar_state : u8
    {
        normal,
        hovered,
        dragging,
    };

    // スクロールバーの溝とつまみ(物理ピクセル)
    struct scrollbar_parts
    {
        rect track;
        rect thumb;
    };

    // 点の下のスクロールバー(target が空なら無い)
    struct scrollbar_hit
    {
        node target;
        int axis = 1;         // スクロールバーの向き(0: 横、1: 縦)
        bool thumb = false;   // つまみの上(false なら溝)
    };

    // canvas の要素に描くときに渡すもの
    struct canvas_context
    {
        rect content;            // 内側(padding と枠線の内側。物理ピクセル、画面の左上が原点。スクロールを含む)
        float scale = 1.0f;      // 論理ピクセルに掛ける倍率(DPI)
        float opacity = 1.0f;    // 先祖の opacity を掛けたもの(描く色に掛ける。color::with_alpha)
        color text_color = color::white();   // 要素か先祖の文字の色(.nss の color。無ければ白。マークなどをこの色で描く)
    };

    // canvas の要素の中身を描く関数(document::paint() の中で、背景の後・子の前に呼ぶ。overflow が hidden / scroll なら切り抜きの中)
    using canvas_painter = std::function<void( draw_list&, const canvas_context& )>;

    struct layout_statistics
    {
        u32 nodes = 0;          // 生きている要素の数
        u32 laid_out = 0;       // 直前の update() で並べ直した要素の数
        u32 measured = 0;       // 大きさを求めた回数(前の結果を使わなかったもの)
        u32 text_layouts = 0;   // 文字を並べ直した回数
        u32 restyled = 0;       // 直前の update() でスタイルを計算し直した要素の数
    };

    // ウィジェット(text_field、checkbox、number_field、dropdown、split_view、dock_space など)の決まり:
    // - 作る: ( document&, interaction& input, [ui_root&,] node parent, const <ウィジェット>_options& = {}, const layout_style& = {} )。要素は
    //   parent の最後の子に作り、ルートの要素は box() で返す。document と interaction は参照で持つのでウィジェットより長く生かす(ui_root も。
    //   作り直すときはウィジェットを先に消す)。コピー・貼り付けをするウィジェット(text_field、number_field)は options の board でクリップボードを受け取る。
    // - 消す: デストラクタで作った要素を消し、document_component なら remove_component() で外す(呼ぶ側は要素を消さなくてよい)。
    // - 毎フレーム: interaction::process() の後、document::update() の前に process()(引数なし)。入力は持っている interaction から読む
    //   (イベント・問い合わせと、直前の入力のコピー frame_input()・経過時間 frame_delta())。戻り値は void で、結果は changed() などで読む。
    // - 例外(理由):
    //   menu_bar・context_menu: ui_root のレイヤーに自分で載るので、interaction でなく ui_root(とレイヤー)を受け取り、そのレイヤーの interaction から読む
    //     (どの interaction かは ui_root が決める。process() に引数が無いのは同じ)。
    //   title_bar: 自分の document と interaction を持つコンテナなので、入力そのものを begin_frame() に渡す(中のウィジェットは input() で作る)。
    //   tooltip: document に 1 つで、ルートに出すので parent を受け取らない。progress_bar: 見せるだけなので interaction も process() も無い。
    //   virtual_list・virtual_grid: 入力を読まず並べるだけなので interaction を持たない。update( focus ) にフォーカスの要素だけを渡す。
    //
    // document の更新に加わるウィジェット(text_field、virtual_list、context_menu など)。document::add_component() で登録し、
    // ウィジェットを消す前に remove_component() で外す(document はウィジェットより長く生かす)
    class document_component
    {
    public:
        // document::update() で並べた後に呼ぶ。並べた結果を読んで要素を置き直したら true(同じ update() の中で並べ直す。
        // 4 回まで。時間は進めない)
        virtual bool after_layout() { return false; }
        // document::paint() で木を描いた後に、登録した順に呼ぶ(入力フィールドのキャレット・選択など、要素の上に重ねるもの)
        virtual void paint_overlay( draw_list& list ) const { (void)list; }
        // 文字の入力を受けているなら、IME の候補ウィンドウを出す位置(物理ピクセル。text_field はフォーカスがある間のキャレット)
        virtual std::optional<rect> text_input_area() const { return std::nullopt; }
        // このフレームに、変換中の文字列を確定した(フォーカスが外れた。呼ぶ側は window::cancel_composition() で IME から消す)
        virtual bool committed_composition() const { return false; }

    protected:
        ~document_component() = default;
    };

    class document final : non_copyable
    {
    public:
        explicit document( text_system& typesetter );
        ~document();

        // 文字の要素に使うフォントの系統と言語(font_library.h。document より長く生かす)。変えるか、fonts の言語や系統が変わると
        // (font_library::version())、文字の要素をすべて並べ直す
        void set_fonts( const font_library& library );
        const font_library* fonts() const noexcept { return m_fonts; }
        text_system& text_engine() const noexcept { return m_text; }   // 作るときに渡したもの(同じ字で別の document を作る)

        node root() const noexcept { return m_root; }   // 画面全体(update() の viewport の大きさ)
        bool alive( node n ) const noexcept;
        // セレクターが要素に合うか(エディタのインスペクタが「合う規則」を並べる)。extra の状態も持つとみなす(:hover などを強制して見る)
        bool matches( const selector& s, node n, state_flags extra = 0 ) const noexcept;

        // 要素を作る(parent の最後の子にする)。消すと子孫もすべて消える
        node create( node parent_node, const layout_style& box_style = {}, const visual_style& paint_style = {} );
        node create( node parent_node, std::string_view classes, const layout_style& box_style = {}, const visual_style& paint_style = {} );   // 要素を作る(classes は空白で区切ったクラス。例: "card big")
        node create_text( node parent_node, std::string_view utf8, const text_content& content = {}, const layout_style& box_style = {} );
        // リッチテキスト(ne/ui/rich_text.h の書き方)の文字の要素
        node create_rich_text( node parent_node, std::string_view markup, const text_content& content = {}, const layout_style& box_style = {} );
        node create_image( node parent_node, const image_content& content, const layout_style& box_style = {} );
        // 中身を painter で直接描く要素(グラフなど)。中身の大きさは 0 なので、大きさは layout で決める
        node create_canvas( node parent_node, canvas_painter painter, const layout_style& box_style = {}, const visual_style& paint_style = {} );
        // 線のアイコン(ne/ui/icons.h)を描く canvas の要素。色は文字の色(先祖から)。大きさは layout(かスタイルシート)で決める。
        // 当たり判定は無い(囲む要素が選ばれる)
        node create_icon( node parent_node, std::string_view name, const layout_style& box_style = {}, const visual_style& paint_style = {} );
        void destroy( node n );
        // parent の子にする。before があればその前、無ければ最後
        void move( node n, node parent_node, node before = {} );

        node parent( node n ) const noexcept;
        node first_child( node n ) const noexcept;
        node next_sibling( node n ) const noexcept;
        // n が ancestor か、その子孫(押した要素がウィジェットの中か、など。どちらかが空なら false)
        bool within( node n, node ancestor ) const noexcept;

        // スタイル。layout() / visual() はスタイルシートを重ねたもの(直前の update() の時点)。
        // edit_*() / set_*() は C++ で書くスタイル。規則の下の始まりの値(CSS のブラウザーの既定に当たる): 規則が書いた項目は
        // 規則の値になる(骨組みは C++、見た目はクラス)。文字のスタイルの受け継ぐ項目は、既定と違えば親から受け継がずこの値を使う。
        // 動かす値(マークの位置・塗りの幅など)も C++ で書き、その項目はクラスの規則で書かない(書くと規則の値になる。
        // set_report_style_conflicts() で見つけられる)。update() で計算し直し、
        // レイアウトに効く項目が変わったときだけ並べ直す(色だけなら並べ直さない)
        const layout_style& layout( node n ) const noexcept;
        layout_style& edit_layout( node n );
        void set_layout( node n, const layout_style& style );
        const visual_style& visual( node n ) const noexcept;
        visual_style& edit_visual( node n );
        void set_visual( node n, const visual_style& style );
        // 要素に効く色(自分か一番近い先祖のもの。アニメーションの値を重ねた、描くときの色)。文字の色はどこにも無ければ、
        // 文字の要素なら text_content の色、ほかは白。キャレットと選択範囲の色はどこにも無いか auto なら std::nullopt
        color shown_text_color( node n ) const noexcept;
        std::optional<color> shown_caret_color( node n ) const noexcept;
        std::optional<color> shown_selection_color( node n ) const noexcept;

        // 直接書く宣言(markup の style=""。CSS のインラインの style と同じく、規則より強く、!important の規則より弱い。
        // patch の !important の宣言は !important の規則よりも強い)。空の patch で消す
        void set_inline_style( node n, const style_patch& patch );

        // スタイルシート(ui/style_sheet.h)。所有者は呼ぶ側(document より長く生かすか、外してから破棄する)。
        // 何枚も重ねられる。合う規則は「レイヤー(component が先)→ 詳しさ → シートの順 → 規則の順」で重ね、後のものが勝つ
        // (CSS の @layer と同じくレイヤーは詳しさより強い。!important の宣言はレイヤーを逆に重ねる)。C++ のスタイル(edit_*() など)の上に重ね、
        // その後に set_inline_style()、!important の規則の順に重ねる。キーフレームは後のレイヤー・後のシートの同じ名前が勝つ。
        // 同じシートを2回足しても1つ(レイヤーを替えたら後のレイヤーへ移す)
        void add_style_sheet( const style_sheet& sheet, style_layer layer = style_layer::application );
        void remove_style_sheet( const style_sheet& sheet );
        // アプリのレイヤーを sheet だけにする(nullptr なら空に)。ウィジェットのレイヤーはそのまま
        void set_style_sheet( const style_sheet* sheet );
        std::size_t style_sheet_count() const noexcept { return m_sheets.size(); }

        // クラス(空白で区切った名前)
        void set_classes( node n, std::string_view classes );
        void add_class( node n, std::string_view name );
        void remove_class( node n, std::string_view name );
        void toggle_class( node n, std::string_view name, bool on );
        bool has_class( node n, std::string_view name ) const;

        // 状態(ui::state_bit)。hover / pressed / focus / focus_visible / focus_within は ui::interaction が付ける
        void set_state( node n, state_flags flags, bool on );
        // 使えるか(state_bit::disabled = .nss の :disabled が付いていない)
        bool enabled( node n ) const noexcept { return ( state( n ) & state_bit::disabled ) == 0; }
        void set_enabled( node n, bool on ) { set_state( n, state_bit::disabled, !on ); }
        // 次のスタイルの計算ではトランジションせず、すぐに行き先の値にする(途中のものも止める)。
        // 要素を別の物として使い回すとき(ui::virtual_grid のセルなど)、前の物の色から動き出さないように
        void skip_transitions( node n );
        // キーフレームのアニメーションを最初からやり直す(遅れも数え直す)
        void restart_animations( node n );
        // 回数の決まったアニメーションがすべて終わった(動いているものが無い。update() の後に見る)。
        // 消えるときの演出: クラスを付けて update() し、これが true になったら destroy する
        bool animation_finished( node n ) const noexcept;
        state_flags state( node n ) const noexcept;

        // 文字・画像の中身
        void set_text( node n, std::string_view content );   // スタイルなし(リッチテキストならスタイルを消す)
        // リッチテキスト(ne/ui/rich_text.h)。範囲のスタイルは、要素のスタイルに、<span class> の規則(span を文字の要素の子とみなして
        // 合わせる。状態は文字の要素のもの)、タグのスタイルの順に重ねる。読めないタグはログに出してそのまま文字にする
        void set_rich_text( node n, std::string_view markup );
        // .nui のタグの間に書いたままの文字(空白・改行と &lt; などを含む)にする。空白と改行の扱いは white-space が決める(markup が使う)
        void set_markup_text( node n, std::string_view raw, bool rich );
        const std::string& text( node n ) const noexcept;   // 要素の文字列(タグを除いたもの)
        // 名前で使う画像を登録する: 文の中の画像(<img=名前>)、.nui の <image>、.nss の url( 名前 )(背景の画像・枠の画像)。
        // size は論理ピクセル(文の中では、0 なら字の大きさの正方形)。登録の無い名前は、文の中では場所だけ空け、背景・枠では描かない
        void set_inline_image( std::string_view name, u32 texture, glm::vec2 size = glm::vec2( 0.0f ) );
        struct inline_image
        {
            image_name name;
            u32 texture = shader::invalid_index;
            glm::vec2 size = glm::vec2( 0.0f );
        };
        const inline_image* find_inline_image( image_name name ) const noexcept;
        const inline_image* find_inline_image( std::string_view name ) const noexcept;   // 名前の画像(登録が無ければ nullptr)
        void set_text_content( node n, const text_content& content );
        // 文字の要素のスタイル(スタイルシートを重ねた後。直前の update() の結果)。文字の要素でなければ nullptr
        const text_content* text_settings( node n ) const noexcept;
        void set_image( node n, const image_content& content );
        void set_canvas( node n, canvas_painter painter );   // canvas の要素の描く関数を替える

        // 要素の言語(BCP 47。HTML の lang、.nui の lang 属性)。子孫の文字の要素は一番近い先祖(自分を含む)の言語で
        // フォントを選ぶ(font_library::fonts( family, language )。漢字の字形を言語で選び分ける)。空なら先祖のもの、
        // どれにも無ければ font_library の今の言語。変えると子孫の文字の要素を並べ直す
        void set_language( node n, std::string_view tag );
        const std::string& language( node n ) const noexcept;   // 要素に付けた言語(先祖のものは含まない)
        std::string_view effective_language( node n ) const noexcept;   // 文字を並べるときに使うもの(先祖から受け継いだものを含む)

        // 要素の説明(.nui の tooltip 属性)。出すのは ui::tooltip(ne/ui/tooltip.h)で、document は文字を持つだけ。空なら無し。
        // 当たり判定の無い要素には出ない(文字の要素は visual_style::hit_testable を true にする)
        void set_tooltip( node n, std::string_view text );
        const std::string& tooltip( node n ) const noexcept;   // 要素に付けたもの(先祖のものは含まない)

        // overflow::scroll の要素の中身をずらす量(論理ピクセル。0 〜 中身の大きさ - 内側の大きさ に収める)
        void set_scroll( node n, glm::vec2 offset );
        glm::vec2 scroll( node n ) const noexcept;
        glm::vec2 scroll_range( node n ) const noexcept;   // ずらせる最大の量(update() の後)

        // レイアウトを求める(変わった部分木だけ)。viewport は物理ピクセル、scale は論理ピクセルに掛ける倍率(DPI)。
        // delta_time(秒)だけトランジションを進める
        void update( glm::vec2 viewport, float factor = 1.0f, float delta_time = 0.0f );
        // トランジションかキーフレームのアニメーションの途中(描き続ける)
        bool animating() const noexcept { return !m_animating.empty() || m_running_animations; }

        // update() の結果(物理ピクセル、画面の左上が原点。スクロールを含む)
        rect bounds( node n ) const noexcept;
        rect content_bounds( node n ) const noexcept;   // 中身の四角(padding と枠線の内側)
        const text_layout* text_layout_of( node n ) const noexcept;
        bool displayed( node n ) const noexcept;   // 要素と先祖がどれも display: none でない(生きている)
        bool visible( node n ) const noexcept;     // displayed() で、visibility が見える(自分か一番近い先祖の visual_style::visible)
        // 要素とその先祖の変形(transform。アニメーションの値を含む)を合わせたもの。bounds() などに掛けると画面の位置になる
        transform_2d screen_transform( node n ) const noexcept;

        // 描く(要素の順に。登録したウィジェットの paint_overlay() はその後。update() の後に呼ぶ)
        void paint( draw_list& list ) const;

        // 更新に加わるウィジェット(document_component)。同じものを2回足しても1つ
        void add_component( document_component& component );
        void remove_component( document_component& component ) noexcept;
        // 登録したウィジェットのうち、文字の入力を受けているものの IME の位置(最初の 1 つ)と、変換中の文字列を確定したものがあるか
        std::optional<rect> text_input_area() const;
        bool committed_composition() const;

        // 点を含む一番手前の要素(切り抜きの外は選ばない。hit_testable が false の要素は飛ばす)
        node hit_test( glm::vec2 point ) const noexcept;

        // スクロールバー(axis 0: 横、1: 縦)。ずらせない向き、または visual_style::scrollbar.visible が false なら空。
        // 太さは当たり判定の太さ(hover_width)
        std::optional<scrollbar_parts> scrollbar( node n, int axis ) const noexcept;
        scrollbar_hit hit_test_scrollbar( glm::vec2 point ) const noexcept;   // 点の下の一番手前のスクロールバー
        void set_scrollbar_state( node n, int axis, scrollbar_state bar_state ) noexcept;   // スクロールバーの描き方だけを変える(並べ直さない)
        scrollbar_state scrollbar_state_of( node n, int axis ) const noexcept;

        const layout_statistics& statistics() const noexcept { return m_statistics; }
        float scale() const noexcept { return m_scale; }   // 直前の update() の倍率(DPI)

        // 同じ要素の同じ項目を、C++ のスタイル(既定と違う値)と規則が別の値で書いていると、規則の値になる(C++ の値は使われない)。
        // 知らせる(on)と、そうなった規則と項目の組を初めて見たときにログに出し、style_conflicts() に残す(2 か所で決めている
        // 所を見つける開発の助け。同じ値なら知らせない。重ねるたびに調べるので遅くなる。エディタはデバッグのビルドで使う)
        struct style_conflict
        {
            std::string selector;   // 食い違った規則のセレクター
            std::string origin;     // 規則を書いた所(ファイル名:行。C++ で足した規則は空)
            style_property property;
        };
        void set_report_style_conflicts( bool on ) noexcept { m_report_conflicts = on; }
        std::span<const style_conflict> style_conflicts() const noexcept { return m_conflicts; }

    private:
        struct node_data;
        struct layout_input;
        class layout_engine;   // 大きさと位置(layout.cpp、layout_flex.cpp、layout_grid.cpp)
        friend class layout_engine;
        struct node_painter;   // paint()(document_paint.cpp)
        struct paint_cache;    // 描画の命令の使い回し(document_paint.cpp)
        struct computed_style;
        struct sheet_entry
        {
            const style_sheet* sheet = nullptr;
            style_layer layer = style_layer::application;
        };
        static constexpr int max_component_passes = 4;

        // 木(document.cpp)
        node_data* get( node n ) noexcept;
        const node_data* get( node n ) const noexcept;
        template <class T>
        std::optional<T> nearest_visual( node n, std::optional<T> visual_style::* item ) const noexcept;
        node handle( u32 index ) const noexcept;
        node allocate();
        void link( u32 index, u32 parent_node, u32 before );
        void unlink( u32 index );
        void destroy_subtree( u32 index );
        void mark_dirty( u32 index );   // 並べ直す(先祖も)
        // 文字の中身を替えて、変わったら並べ直す(markup に書いたままの文字は変えない)
        void replace_text( u32 index, std::string_view content );
        void replace_rich_text( u32 index, std::string_view markup );
        void show_markup_text( u32 index, white_space_collapse collapse );
        template <class F>
        void visit_children( const node_data& n, bool front_first, F&& visit ) const;   // 子を描く順に(document_nodes.h)
        void touch_paint( u32 index ) noexcept;   // 描く中身が変わった(先祖も。次の paint() で前の命令を使わない)
        void layout_pass( glm::vec2 viewport, float factor );   // スタイル・トランジション・アニメーションを進めて並べる(update() の1回分)

        // スタイル(document_style.cpp)
        // 状態・クラスが変わったときにスタイルを計算し直す範囲(スタイルシートの style_dependencies から決める)
        enum class restyle_scope : u8
        {
            none,       // どの規則も依らない
            self,       // 変わった要素だけ
            children,   // 変わった要素と子
            subtree,    // 変わった要素と子孫すべて
        };
        void request_restyle( u32 index );
        void request_restyle( u32 index, restyle_scope scope );
        void request_restyle_subtree( u32 index );
        restyle_scope scope_of_states( state_flags changed ) const noexcept;
        restyle_scope scope_of_classes( std::span<const u32> before, std::span<const u32> after ) const noexcept;
        void restyle();
        void restyle_from_top( u32 index );   // マークの付いた先祖から順に
        void restyle_node( u32 index );
        computed_style cascade( u32 index ) const;
        glm::vec2 logical_viewport() const noexcept { return m_scale > 0.0f ? m_viewport / m_scale : glm::vec2( 0.0f ); }   // vw・vh の基準
        bool styles_cascade() const noexcept { return !m_sheets.empty() || m_inline_styles; }   // 規則か直接書いた宣言がある
        bool apply_text_content( u32 index, const text_content& content );
        void resolve_span_formats( u32 index, const text_content& content );
        bool matches( const selector& s, u32 index ) const noexcept;
        // classes・states を持つ、parent の子の要素とみなして合わせる。target は順番の条件を調べる要素(リッチテキストの span は
        // 子の並びに入らないので no_node。順番の条件には合わない)
        bool matches( const selector& s, std::span<const u32> classes, state_flags states, u32 parent_node, u32 target ) const noexcept;
        bool order_matches( const selector::part& part, u32 index ) const noexcept;
        bool sheets_have_ancestor_conditions() const noexcept;
        void children_changed( u32 parent_node );     // 子を足した・外した(順番の条件の規則があれば、次の restyle() で子を計算し直す)
        void request_restyle_reordered();             // 並びの変わった子を計算し直す
        const keyframes* find_keyframes( std::string_view name ) const noexcept;

        void relayout_texts();   // 文字の要素をすべて並べ直す(フォントが変わった)
        // 要素の系統の並び(language は effective_language())
        std::span<const font* const> fonts_for( const text_content& content, std::string_view tag ) const;
        std::span<const font* const> fonts_for_family( std::string_view family, std::string_view tag ) const;
        std::string_view effective_language( const node_data& n ) const noexcept;
        void relayout_texts_in( u32 index );   // index と子孫の文字の要素を並べ直す

        // 動き(document_motion.cpp)
        void start_transitions( u32 index, const layout_style& to_layout, const visual_style& to_visual, std::span<const transition_spec> specs );
        void hold_transitioning_values( u32 index, layout_style& box_style, visual_style& paint_style );
        void mark_appearing( u32 index );   // 見えるようになった要素の子孫のうち、この後計算し直すものに付ける
        void measure_transition_targets();   // 大きさのトランジションの行き先を、並べて求める
        void advance_transitions();
        void update_animations( u32 index, std::span<const animation_spec> specs );
        void advance_animations();

        // 描く(document_paint.cpp)
        transform_2d local_transform( const visual_style& v, const rect& box ) const noexcept;   // 要素の四角 box(物理ピクセル)の変形
        std::optional<scrollbar_parts> bar_parts( const node_data& n, const rect& box, int axis, float thickness ) const noexcept;

        text_system& m_text;
        const font_library* m_fonts = nullptr;
        u64 m_fonts_version = 0;   // 並べたときの m_fonts->version()
        bool m_languages = false;  // どれかの要素に言語を付けた(動かしたときに受け継ぐ言語が変わりうる)
        std::vector<inline_image> m_inline_images;
        std::vector<node_data> m_nodes;
        std::vector<u32> m_free;
        std::vector<std::unique_ptr<text_node>> m_spare_texts;   // 消した文字の要素の中身(作るときに使い回す。数に上限)
        node m_root;
        std::vector<document_component*> m_components;   // 並べた後に置き直すウィジェット(update() が after_layout() を呼ぶ)

        std::vector<sheet_entry> m_sheets;   // 重ねる順(ウィジェットのレイヤー → アプリのレイヤー、足した順)
        bool m_ancestor_conditions = false;  // どれかのシートに先祖の条件のある規則がある(restyle() で求める)
        u64 m_sheet_version = 0;             // シートのバージョンの和(並びが変わったら 0 に戻して計算し直す)
        std::vector<u32> m_restyle;          // スタイルを計算し直す要素
        std::vector<u32> m_reordered;       // 子の並びが変わった親(順番の条件の規則があるときだけ)
        std::vector<u32> m_class_scratch;    // set_classes() の作業用(毎回確保しない)
        std::vector<u32> m_restyle_chain;    // restyle_from_top() の作業用
        bool m_viewport_styles = false;      // vw・vh を使った要素がある(画面の大きさが変わったら計算し直す)
        bool m_inline_styles = false;        // set_inline_style() を使った
        bool m_parent_dependents = false;    // 受け継がない項目を inherit で書いた要素がある(親が変わったら子を計算し直す)

        bool m_unmeasured_transitions = false;   // 行き先の大きさをまだ求めていないトランジションがある
        std::vector<u32> m_animating;        // トランジションの途中の要素
        std::vector<u32> m_keyframed;        // キーフレームのアニメーションを持つ要素
        bool m_running_animations = false;   // 終わっていないアニメーションがある
        float m_time = 0.0f;                 // トランジションの時刻(update() の delta_time の合計)

        std::unique_ptr<paint_cache> m_paint_cache;   // paint() const が書き換える(前のフレームの命令と、要素ごとの区間)

        glm::vec2 m_viewport = glm::vec2( 0.0f );
        float m_scale = 1.0f;
        layout_statistics m_statistics;
        bool m_report_conflicts = false;
        mutable std::vector<style_conflict> m_conflicts;   // cascade() const が足す
    };
}
