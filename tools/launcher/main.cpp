// ne_launcher: ne のゲームのプロジェクトを作り、開き、ビルドして、ゲームとエディタを起動する(ne_project の GUI)。
//
// 画面(ui::document。要素の木は launcher_view.cpp、見た目は launcher_style.cpp。ランチャーはアセットを持たない)。main.cpp は外枠(ウィンドウ・右上のボタン・
// 入力の振り分け)・ページの切り替え・ページの頼みの受け渡し・設定と言語だけを持ち、中身はページごとのファイル:
// - タイトルバーは自分で描く(window_desc::custom_title_bar)。帯も題名も出さず、右上に最小化・最大化・閉じるのボタン
//   (ui::title_bar)だけを重ねる。見出しの行の空いた所が Windows のタイトルバー(ドラッグで動かす)になる
// - 左の帯: 「プロジェクト」と「新しいプロジェクト」を切り替える。下に ne のバージョン
// - プロジェクト(projects_page.h): 最近開いたもの(%LOCALAPPDATA%\ne\recent_projects.txt)のカード(左にプロジェクトのアイコン。icon_textures.h)。押して選ぶと、その下に
//   ゲームを実行・エディタを開く・ビルド・IDE で開く・一覧から外す が出る(ビルドはいつも Release)。上の検索フィールドと並べ方(最近使った順・名前順)で絞る。「開く…」で既存のフォルダを足す
// - 新しいプロジェクト(create_page.h): 名前・置く場所・アイコン(画像を選ぶ。既定は ne のアイコン)・ゲームが対応する言語(language_picker.h。
//   入るフォントと大きさを見せる)。書いている間に確認、
//   作るフォルダを見せる(project::create() と同じ規則)
// - 設定(settings_page.h): UI の言語と大きさ、新しいプロジェクトを置く場所の既定、コードエディタ。ランチャーとエディタの共通の設定
//   (ne/editor/user_settings.h)に保存する。テキストは launcher_texts.cpp の表(日本語・英語)から引く
// - 下の出力(build_output.h): 状態(待機中・ビルド中・完了・失敗)、ninja の [n/m] から求めた進み具合、警告とエラーの数(押すとそれだけを出す。
//   もう一度押すと全部)、コピー(見えている行をクリップボードへ)、ログ(色分け。build_log.h。見えている行だけを作る ui::virtual_list)。ビルドは別のスレッドで動かし、止められる。起動したゲームとエディタは待たない
//
// 字はエディタと同じ Noto Sans(editor::editor_fonts。ne_deploy_editor() が隣に置く)。

#include "ne/app/application.h"
#include "ne/app/standard_pipeline.h"
#include "ne/core/language_catalog.h"
#include "ne/core/log.h"
#include "ne/core/utf8.h"
#include "ne/editor/editor_fonts.h"
#include "ne/editor/text_catalog.h"
#include "ne/editor/user_settings.h"
#include "ne/platform/clipboard.h"
#include "ne/platform/file_dialog.h"
#include "ne/platform/platform.h"
#include "ne/project/build.h"
#include "ne/project/project.h"
#include "ne/rhi/agility_sdk.h"
#include "ne/ui/document.h"
#include "ne/ui/draw_list.h"
#include "ne/ui/interaction.h"
#include "ne/ui/markup.h"
#include "ne/ui/render_feature.h"
#include "ne/ui/style_sheet.h"
#include "ne/ui/text.h"
#include "ne/ui/title_bar.h"
#include "ne/ui/ui_root.h"

#include "build_output.h"
#include "create_page.h"
#include "icon_textures.h"
#include "launcher_texts.h"
#include "launcher_view.h"
#include "projects_page.h"
#include "settings_page.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

NE_AGILITY_SDK_EXPORTS()

namespace
{
    namespace project = ne::project;
    namespace ui = ne::ui;

    // OS のクリップボード(入力フィールドのコピー・貼り付け)
    class os_clipboard final : public ui::clipboard
    {
    public:
        std::string text() override { return ne::platform::clipboard_text(); }
        void set_text( std::string_view utf8 ) override { ne::platform::set_clipboard_text( utf8 ); }
    };

    // icon_textures をページに渡す形に
    class texture_icons final : public launcher::icon_source
    {
    public:
        explicit texture_icons( ne::rhi::device& device ) : m_textures( device ) {}
        ui::image_content get( const std::filesystem::path& path, bool* ok ) override { return m_textures.get( path, ok ); }
        void keep_only( std::span<const std::filesystem::path> paths ) override { m_textures.keep_only( paths ); }

    private:
        launcher::icon_textures m_textures;
    };

    enum class page
    {
        projects,
        create,
        settings,
    };

    // ランチャーからはいつも Release でビルドして起動する(デバッグは IDE で)
    constexpr project::configuration launch_configuration = project::configuration::release;

    class launcher_app final : public ne::app::application
    {
    public:
        explicit launcher_app( ne::app::runtime& rt )
            : m_rt( rt ),
              m_settings( launcher::settings_store::load( ne::editor::user_settings_path() ) ),
              m_fonts( rt.jobs(), "ne.editor", m_settings.values.language ),
              m_doc( m_text ),
              m_input( m_doc, { .gamepad_navigation = false } ),
              m_window_buttons( m_text ),
              m_root( m_text ),
              m_localizer( m_doc, m_texts ),
              m_popup_localizer( m_root.popup_document(), m_texts ),
              m_markup( ui::parse_markup( launcher::launcher_markup(), "launcher.nui" ).markup ),
              m_icons( std::make_unique<texture_icons>( rt.device() ) )
        {
            launcher::add_launcher_texts( m_texts );
            m_texts.set_language( ne::editor::effective_language( m_settings.values, ne::platform::ui_language() ) );
            ui::parse_style_sheet( launcher::launcher_style(), m_sheet, "launcher.nss" );
            m_doc.add_style_sheet( m_sheet );
            m_doc.set_fonts( m_fonts.library() );
            m_root.set_fonts( m_fonts.library() );
            m_root.add_style_sheet( m_sheet );   // ポップアップもランチャーの見た目で
            m_main_layer = m_root.add_layer( m_doc, m_input, { .order = 0, .default_focus = true } );
            m_buttons_layer = m_root.add_layer( m_window_buttons.doc(), m_window_buttons.input(), { .order = 10, .takes_focus = false } );
            ui::parse_style_sheet( launcher::window_buttons_style(), m_window_buttons.style(), "window_buttons.nss" );
            m_window_buttons.style_changed();
            build_view();
            m_localizer.apply( m_doc.root() );   // "@キー" を今の言語のテキストに
            show( page::projects );
        }

        bool update( ne::app::frame_context& frame ) override
        {
            m_fonts.update();
            m_output->update( frame.delta_time );

            // 1. 入力(当たり判定は前のフレームのレイアウト)。ui_root が手前から振り分ける: ポップアップ(言語の一覧)→ 右上のボタン → 本体
            m_root.begin_frame( frame.input, {}, frame.delta_time );
            const ne::platform::input_state& input = m_root.input( m_main_layer );
            m_window_buttons.begin_frame( m_root.input( m_buttons_layer ), frame.delta_time );
            apply_window_action( m_window_buttons.action() );
            m_input.process( input, {}, frame.delta_time );
            frame.focus.add( m_root.popup_interaction() );
            frame.focus.add( m_window_buttons.input() );
            frame.focus.add( m_input );
            m_create_page->process();
            m_settings_page->process();
            if( m_settings_page->language_changed() )
            {
                apply_language();
            }

            // 2. 押されたものに応じて動く
            handle_navigation();
            m_projects_page->process( m_output->building() );
            handle_projects();
            handle_create();
            m_output->process();
            if( m_projects_page->icons_changed() || m_create_page->icon_changed() )
            {
                release_unused_icons();
            }

            // 3. 状態を要素へコピー、並べて描く
            m_localizer.refresh();
            m_popup_localizer.refresh();
            m_output->refresh();
            m_projects_page->refresh( m_output->building() );
            m_output->update_list( m_input.focus() );
            const auto size = m_rt.window().client_size();
            const glm::vec2 viewport( static_cast<float>( std::max( size.width, 1u ) ), static_cast<float>( std::max( size.height, 1u ) ) );
            const float scale = m_rt.window().dpi_scale() * m_settings.values.ui_scale;   // UI の大きさ(設定)
            m_doc.update( viewport, scale, frame.delta_time );
            m_create_page->place( viewport, scale );   // 言語の一覧を「＋ 言語を追加」に合わせる(本体を並べた後)
            m_root.end_frame( viewport, scale );
            m_window_buttons.end_frame( viewport, scale, { .maximized = m_rt.window().maximized(), .active = m_rt.window().active() } );
            m_rt.window().set_title_bar_layout( title_bar_layout() );
            ui::draw_list& list = m_lists[ frame.packet_index ];
            list.clear();
            m_doc.paint( list );
            m_root.paint( list );             // ポップアップ(言語の一覧)
            m_window_buttons.paint( list );   // 一番手前
            frame.packet.parameters.set( ui::ui_overlay{ &list } );
            // 必要なときだけ描く: UI の中身が変わったときだけ(ウィンドウの大きさの変化と最初の 1 回はエンジンが描く)
            const ne::u64 ui_hash = list.content_hash();
            frame.packet.changed = ui_hash != m_ui_hash;
            m_ui_hash = ui_hash;
            return true;   // ウィンドウを閉じて終わる
        }

    private:
        // --- 画面を作る ---

        void build_view()
        {
            m_view = m_markup.instantiate( m_doc, m_doc.root() );
            const auto find = [ this ]( std::string_view id ) { return m_view.find( id ); };
            m_nav_projects = find( "nav-projects" );
            m_nav_create = find( "nav-create" );
            m_nav_settings = find( "nav-settings" );
            m_projects_view = find( "projects-view" );
            m_create_view = find( "create-view" );
            m_settings_view = find( "settings-view" );
            m_projects_header = find( "projects-header" );
            m_create_header = find( "create-header" );
            m_settings_header = find( "settings-header" );
            m_doc.set_text( find( "engine-version" ), std::format( "ne {}", project::engine_version() ) );

            const launcher::page_context context{ .doc = m_doc, .input = m_input, .markup = m_markup, .view = m_view, .localizer = m_localizer, .texts = m_texts,
                                                    .board = &m_clipboard };
            const std::filesystem::path data = ne::platform::user_data_directory();
            m_projects_page = std::make_unique<launcher::projects_page>( context, m_settings, *m_icons,
                                                                         data.empty() ? std::filesystem::path() : data / "recent_projects.txt" );
            // ゲームが対応する言語: 初めは OS の言語(表に無ければ English)
            m_create_page = std::make_unique<launcher::create_page>( context, m_root, m_popup_localizer, *m_icons,
                                                                std::vector<std::string>{ std::string( ne::default_language( ne::platform::ui_language() ) ) } );
            m_create_page->use_default_parent( default_parent() );
            m_settings_page = std::make_unique<launcher::settings_page>( context, m_settings, []( std::string_view title, const std::filesystem::path& start ) {
                return ne::platform::choose_folder( title, start );
            } );
            m_output = std::make_unique<launcher::build_output>( context, []( std::string_view text ) { return ne::platform::set_clipboard_text( text ); } );
            release_unused_icons();
        }

        // --- 入力 ---

        void handle_navigation()
        {
            if( m_input.clicked( m_nav_projects ) )
            {
                show( page::projects );
            }
            if( m_input.clicked( m_nav_settings ) )
            {
                show( page::settings );
            }
            if( m_input.clicked( m_nav_create ) )
            {
                show( page::create );
            }
        }

        void handle_projects()
        {
            for( const launcher::projects_request& r : m_projects_page->requests() )
            {
                switch( r.action )
                {
                case launcher::projects_action::start:
                {
                    const project::project_info target = *r.project;   // remember() がカードを作り直す前にコピーする
                    m_output->start( launcher::start_background_build( target, launch_configuration, r.after, launcher::project_messages( m_texts ) ),
                                     std::format( "{}(Release)", target.name ) );
                    m_projects_page->remember( target.folder );
                    return;
                }
                case launcher::projects_action::open_in_ide:
                {
                    const project::ide ide = launcher::to_ide( m_settings.values.ide );
                    if( auto opened = project::open_in_ide( *r.project, ide, launcher::project_messages( m_texts ) ); !opened )
                    {
                        m_output->push( opened.error().message, launcher::log_kind::error );
                    }
                    else
                    {
                        m_output->push( m_texts.format( "log.ide_opened", r.project->name, project::ide_name( ide ) ), launcher::log_kind::ok );
                    }
                    return;
                }
                case launcher::projects_action::open_existing: open_existing(); return;
                case launcher::projects_action::create: show( page::create ); break;
                }
            }
        }

        void handle_create()
        {
            for( const launcher::create_request& r : m_create_page->requests() )
            {
                switch( r.action )
                {
                case launcher::create_action::choose_parent:
                    if( auto chosen = ne::platform::choose_folder( m_texts( "dialog.project_parent" ), r.folder ) )
                    {
                        m_create_page->set_parent( *chosen );
                    }
                    break;
                case launcher::create_action::choose_icon:
                {
                    const ne::platform::file_filter filters[] = { { m_texts( "dialog.images" ), "*.png;*.jpg;*.jpeg;*.bmp;*.tga;*.gif;*.ico" } };
                    if( auto chosen = ne::platform::choose_file( m_texts( "dialog.icon" ), filters, r.folder ) )
                    {
                        m_create_page->set_icon( *chosen );
                        release_unused_icons();
                    }
                    break;
                }
                case launcher::create_action::created:
                    m_output->push( m_texts.format( "log.created", ne::path_to_utf8( r.folder ) ), launcher::log_kind::ok );
                    m_projects_page->remember( r.folder );
                    show( page::projects );
                    break;
                }
            }
        }

        // --- 操作 ---

        void open_existing()
        {
            auto chosen = ne::platform::choose_folder( m_texts( "dialog.open_project" ) );
            if( !chosen )
            {
                return;
            }
            if( auto opened = project::open( *chosen, launcher::project_messages( m_texts ) ); !opened )
            {
                m_output->push( opened.error().message, launcher::log_kind::error );
                return;
            }
            m_projects_page->remember( *chosen );
            show( page::projects );
        }

        // 一覧のカードと、新しいプロジェクトのアイコンで使っていないテクスチャを捨てる
        void release_unused_icons()
        {
            std::vector<std::filesystem::path> used = m_projects_page->icons_in_use();
            used.push_back( m_create_page->icon() );
            m_icons->keep_only( used );
        }

        void show( page p )
        {
            if( p != m_page )
            {
                m_page = p;
                m_doc.restart_animations( view_of( p ) );   // 出てきたページを浮かび上がらせる(.view の page-in)
            }
            m_create_page->hidden();
            m_output->set_visible( p == page::projects );   // 出力はプロジェクト一覧だけ
            m_doc.toggle_class( m_projects_view, "hidden", p != page::projects );
            m_doc.toggle_class( m_create_view, "hidden", p != page::create );
            m_doc.toggle_class( m_settings_view, "hidden", p != page::settings );
            m_doc.set_state( m_nav_projects, ui::state_bit::selected, p == page::projects );
            m_doc.set_state( m_nav_create, ui::state_bit::selected, p == page::create );
            m_doc.set_state( m_nav_settings, ui::state_bit::selected, p == page::settings );
            if( p == page::create )
            {
                m_create_page->shown( default_parent() );   // 設定の「置く場所」を変えたかもしれない
            }
        }

        ui::node view_of( page p ) const noexcept
        {
            return p == page::projects ? m_projects_view : p == page::create ? m_create_view : m_settings_view;
        }

        // 新しいプロジェクトを置く場所の初め: 設定の場所、無ければ最近のプロジェクトの親、それも無ければ今のフォルダ
        std::filesystem::path default_parent() const
        {
            if( !m_settings.values.project_folder.empty() )
            {
                return m_settings.values.project_folder;
            }
            const std::vector<std::filesystem::path>& recent = m_projects_page->recent();
            return recent.empty() ? std::filesystem::current_path() : recent.front().parent_path();
        }

        // --- ウィンドウ ---

        void apply_window_action( ui::title_bar_action action )
        {
            ne::platform::window& window = m_rt.window();
            switch( action )
            {
            case ui::title_bar_action::minimize: window.minimize(); break;
            case ui::title_bar_action::toggle_maximize: window.toggle_maximize(); break;
            case ui::title_bar_action::close: window.request_close(); break;
            case ui::title_bar_action::none: break;
            }
        }

        // Windows に渡す当たり判定: 右上のボタンと、見出しの行(の高さまで)。行の中で押せる要素(focusable か、カーソルの形を
        // 持つもの)は UI として扱い、それ以外の空いた所をタイトルバー(ドラッグで動かす)にする。並べた後に呼ぶ
        ne::platform::title_bar_layout title_bar_layout() const
        {
            ne::platform::title_bar_layout layout = m_window_buttons.layout();
            const ui::node header = m_doc.displayed( m_projects_header ) ? m_projects_header
                                    : m_doc.displayed( m_create_header ) ? m_create_header
                                                                         : m_settings_header;
            const float band = m_doc.bounds( header ).max.y;
            layout.height = static_cast<ne::i32>( std::ceil( band ) );
            collect_interactive( m_doc.root(), band, layout.interactive );
            return layout;
        }

        void collect_interactive( ui::node n, float band, std::vector<ne::platform::pixel_rect>& out ) const
        {
            if( !m_doc.displayed( n ) )
            {
                return;
            }
            const ui::rect r = m_doc.bounds( n );
            if( r.min.y >= band )
            {
                return;   // 子も行より下
            }
            const ui::visual_style& look = m_doc.visual( n );
            if( look.focusable || look.cursor.has_value() )
            {
                out.push_back( { static_cast<ne::i32>( std::floor( r.min.x ) ), static_cast<ne::i32>( std::floor( r.min.y ) ),
                                 static_cast<ne::i32>( std::ceil( r.max.x ) ), static_cast<ne::i32>( std::ceil( r.max.y ) ) } );
                return;   // 中もまとめて UI
            }
            for( ui::node c = m_doc.first_child( n ); c.valid(); c = m_doc.next_sibling( c ) )
            {
                collect_interactive( c, band, out );
            }
        }

        // 設定の言語を変えた: テキスト(document_localizer が次の refresh() で書き直す)・字形・C++ が書いたテキストを今の言語に
        void apply_language()
        {
            m_texts.set_language( ne::editor::effective_language( m_settings.values, ne::platform::ui_language() ) );
            m_fonts.set_language( m_settings.values.language );
            m_settings_page->refresh_texts();
            m_create_page->refresh_texts();
            m_projects_page->refresh_texts();
        }

        // 並びの逆の順に壊れる: ページ(ビルドを止めて待つ。document に登録している)→ 要素の木 → 見た目 → フォント
        ne::app::runtime& m_rt;
        launcher::settings_store m_settings;   // ランチャーとエディタの設定(ページが変えて保存する)
        ne::editor::text_catalog m_texts;       // テキスト(launcher_texts.cpp)
        ne::editor::editor_fonts m_fonts;
        ui::text_system m_text;
        ui::style_sheet m_sheet;
        ui::document m_doc;
        ui::interaction m_input;
        ui::title_bar m_window_buttons;   // 右上の最小化・最大化・閉じる
        ui::ui_root m_root;               // 入力の振り分け(本体・右上のボタン)と、一番手前のポップアップのレイヤー(言語の一覧)
        ui::ui_layer m_main_layer = ui::no_layer;
        ui::ui_layer m_buttons_layer = ui::no_layer;
        ne::ui::document_localizer m_localizer;
        ne::ui::document_localizer m_popup_localizer;   // ポップアップのレイヤーの "@キー"
        os_clipboard m_clipboard;
        ui::markup m_markup;
        std::unique_ptr<launcher::icon_source> m_icons;   // プロジェクトと、新しいプロジェクトで選んだ画像のアイコン
        std::array<ui::draw_list, ne::app::frame_packet_count> m_lists;

        ui::markup_instance m_view;
        ui::node m_nav_projects, m_nav_create, m_nav_settings, m_projects_view, m_create_view, m_settings_view;
        page m_page = page::projects;   // 出しているページ(起動したときは、作ったときに始まる page-in で浮かび上がる)
        ui::node m_projects_header, m_create_header, m_settings_header;
        std::unique_ptr<launcher::projects_page> m_projects_page;
        std::unique_ptr<launcher::create_page> m_create_page;
        std::unique_ptr<launcher::settings_page> m_settings_page;
        std::unique_ptr<launcher::build_output> m_output;
        ne::u64 m_ui_hash = 0;   // 前のフレームの UI の中身
    };
}

int main()
{
    ne::app::runtime_desc desc;
    desc.window = { .title = "ne launcher", .width = 1100, .height = 760, .custom_title_bar = true };   // 題名はタスクバーにだけ出る
    desc.pipeline = std::string( ne::app::ui_pipeline );   // UI だけを描く
    desc.features = ne::app::register_ui_features;
    desc.assets = false;   // アセットを使わない
    return ne::app::run( desc, []( ne::app::runtime& rt ) -> ne::result<std::unique_ptr<ne::app::application>> {
        return std::unique_ptr<ne::app::application>( new launcher_app( rt ) );
    } );
}
