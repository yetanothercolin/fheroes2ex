// fheroes2ex: grouped load-game selection. GPL-2.0-or-later.
#include "dialog_save_browser.h"

#include <algorithm>
#include <optional>
#include <utility>

#include "cursor.h"
#include "campaign_savedata.h"
#include "dialog.h"
#include "game_assets.h"
#include "game_hotkeys.h"
#include "game_io.h"
#include "icn.h"
#include "interface_list.h"
#include "localevent.h"
#include "save_browser.h"
#include "screen.h"
#include "settings.h"
#include "system.h"
#include "translations.h"
#include "ui_button.h"
#include "ui_dialog.h"
#include "ui_text.h"
#include "ui_window.h"
#include "world.h"

namespace
{
    struct Row
    {
        size_t id{ 0 };
    };

    class SaveList final : public Interface::ListBox<Row>
    {
    public:
        SaveList( const fheroes2::Point & origin, const fheroes2::Rect & area, const fheroes2ex::SaveBrowser & browser )
            : ListBox( origin ), _background( fheroes2::Display::instance(), area.x, area.y, area.width, area.height ), _browser( browser ), _width( area.width )
        {}

        void RedrawBackground( const fheroes2::Point & ) override { _background.restore(); }
        void ActionCurrentUp() override {}
        void ActionCurrentDn() override {}
        void ActionListDoubleClick( Row & ) override { _activate = true; }
        void ActionListSingleClick( Row & row ) override { _activate = _browser.entry( row.id ).isGroup(); }
        void ActionListPressRight( Row & row ) override
        {
            const auto & entry = _browser.entry( row.id );
            std::string body = entry.detail;
            if ( entry.file ) {
                body = entry.file->name + "\n\n" + entry.file->filename;
            }
            else if ( !entry.runId.empty() ) {
                body += "\n\n" + entry.runId;
            }
            fheroes2::showStandardTextMessage( entry.name, body, Dialog::ZERO );
        }
        bool takeActivation() { return std::exchange( _activate, false ); }
        void RedrawItem( const Row & row, int32_t x, int32_t y, const bool selected ) override
        {
            const auto & entry = _browser.entry( row.id );
            auto & display = fheroes2::Display::instance();
            const auto font = selected ? fheroes2::FontType::normalYellow() : fheroes2::FontType::normalWhite();
            const bool topGroup = entry.isGroup() && _browser.current() == 0;
            fheroes2::Text title( ( entry.isGroup() ? "> " : "" ) + entry.name, font );
            const fheroes2::Text latest( topGroup ? " - " + fheroes2ex::formatSaveBrowserDate( entry.modified ) : "", font );
            title.fitToOneRow( topGroup ? _width - 10 - latest.width() : _width - 150 );
            title.draw( x + 5, y + 1, display );
            if ( topGroup ) latest.draw( x + 5 + title.width(), y + 1, display );
            std::string detail = entry.detail;
            if ( entry.file ) {
                const auto & file = *entry.file;
                detail = fheroes2ex::SaveBrowser::isAutosave( file.filename ) ? file.name + " - " : "";
                detail += std::string( _( "Month" ) ) + ' ' + std::to_string( file.worldMonth ) + ", " + _( "Week" ) + ' '
                          + std::to_string( file.worldWeek ) + ", " + _( "Day" ) + ' ' + std::to_string( file.worldDay );
            }
            fheroes2::Text subtitle( detail, fheroes2::FontType::smallWhite() );
            subtitle.fitToOneRow( topGroup ? _width - 10 : _width - 150 );
            subtitle.draw( x + 5, y + 19, display );
            if ( !topGroup ) {
                const fheroes2::Text date( entry.modified ? fheroes2ex::formatSaveBrowserDate( entry.modified ) : "", fheroes2::FontType::smallWhite() );
                date.draw( x + _width - 142, y + 8, display );
            }
        }

    private:
        fheroes2::ImageRestorer _background;
        const fheroes2ex::SaveBrowser & _browser;
        int32_t _width;
        bool _activate{ false };
    };
}

namespace fheroes2ex
{
    std::string selectGroupedSaveFile( const std::string & lastFile )
    {
        std::optional<Maps::FileInfo> current;
        const auto & settings = Settings::Get();
        if ( world.CountDay() > 0 && !settings.getCurrentMapInfo().filename.empty() ) {
            current = settings.getCurrentMapInfo();
            auto & grouping = current->saveGrouping;
            grouping.scenarioFile = current->filename;
            grouping.hasSeed = true;
            grouping.seed = world.GetMapSeed();
            grouping.isCampaign = settings.isCampaignGameType();
            if ( grouping.isCampaign ) {
                const auto & campaign = Campaign::CampaignSaveData::Get();
                grouping.campaignRun = campaign.getPlaythroughId();
                grouping.campaign = campaign.getCampaignID();
                grouping.chapter = campaign.getCurrentScenarioID();
            }
        }
        return showSaveBrowser( readSaveBrowserFiles( Game::GetSaveDir(), Game::GetSaveFileExtension() ), lastFile, current ? &*current : nullptr );
    }

    std::string showSaveBrowser( MapsFileInfoList files, const std::string & lastFile, const Maps::FileInfo * currentScenario )
    {
        const CursorRestorer cursor( true, Cursor::POINTER );
        SaveBrowser browser( std::move( files ) );
        auto & display = fheroes2::Display::instance();
        auto & settings = Settings::Get();
        fheroes2::StandardWindow window( 528, std::min( 490, display.height() - 100 ), true, display );
        const auto area = window.activeArea();
        const fheroes2::Rect listArea( area.x + 16, area.y + 94, area.width - 54, area.height - 152 );
        const fheroes2::Rect nameHeader( listArea.x, listArea.y - 22, listArea.width - 148, 20 );
        const fheroes2::Rect dateHeader( listArea.x + listArea.width - 148, nameHeader.y, 148, 20 );
        const fheroes2::Rect pathArea( area.x + 115, area.y + 37, area.width - 130, 20 );
        const fheroes2::Rect footer( area.x + 8, area.y + area.height - 46, area.width - 16, 42 );
        window.applyTextBackgroundShading( listArea );
        fheroes2::ImageRestorer pathBackground( display, pathArea.x, pathArea.y, pathArea.width, pathArea.height );
        fheroes2::ImageRestorer headerBackground( display, nameHeader.x, nameHeader.y, listArea.width, 20 );
        fheroes2::ImageRestorer footerBackground( display, footer.x, footer.y, footer.width, footer.height );
        const fheroes2::Text title( _( "Load Game" ), fheroes2::FontType::normalYellow() );
        title.draw( area.x + ( area.width - title.width() ) / 2, area.y + 8, display );
        fheroes2::ButtonSprite backButton, actionButton, cancelButton;
        window.renderTextAdaptedButtonSprite( backButton, _( "BACK" ), { 12, 30 }, fheroes2::StandardWindow::Padding::TOP_LEFT );

        SaveList list( area.getPosition(), listArea, browser );
        list.SetAreaItems( listArea );
        list.SetAreaMaxItems( std::max( 1, listArea.height / 34 ) );
        const int scrollIcn = settings.isEvilInterfaceEnabled() ? ICN::SCROLLE : ICN::SCROLL;
        const int scrollX = area.x + area.width - 28;
        window.renderScrollbarBackground( { scrollX - 1, listArea.y, 16, listArea.height }, settings.isEvilInterfaceEnabled() );
        list.SetScrollButtonUp( scrollIcn, 0, 1, { scrollX, listArea.y + 1 } );
        list.SetScrollButtonDn( scrollIcn, 2, 3, { scrollX, listArea.y + listArea.height - 15 } );
        list.setScrollBarArea( { scrollX + 2, listArea.y + 19, 10, listArea.height - 38 } );
        list.setScrollBarImage( Assets::getImage( scrollIcn, 4 ) );
        std::vector<Row> rows;
        const auto refresh = [&]( const std::optional<size_t> selected ) {
            rows.clear();
            for ( const size_t id : browser.visible() ) rows.push_back( { id } );
            list.SetListContent( rows );
            if ( !rows.empty() ) {
                auto match = selected ? std::find_if( rows.begin(), rows.end(), [&]( const Row & row ) { return row.id == *selected; } ) : rows.end();
                if ( match == rows.end() && browser.canBack() ) {
                    match = std::find_if( rows.begin(), rows.end(), [&]( const Row & row ) {
                        const auto & entry = browser.entry( row.id );
                        return !entry.file || !SaveBrowser::isAutosave( entry.file->filename );
                    } );
                }
                list.SetCurrent( match == rows.end() ? size_t{ 0 } : static_cast<size_t>( match - rows.begin() ) );
            }
            list.updateScrollBarImage();
        };
        size_t previous = 0;
        if ( currentScenario ) browser.openForScenario( *currentScenario );
        else {
            previous = browser.findFile( lastFile );
            while ( previous && browser.entry( previous ).parent != 0 ) previous = browser.entry( previous ).parent;
        }
        refresh( previous ? std::optional<size_t>( previous ) : std::nullopt );

        const auto render = [&]() {
            pathBackground.restore();
            headerBackground.restore();
            footerBackground.restore();
            std::string breadcrumb = browser.path();
            fheroes2::Text path( breadcrumb, fheroes2::FontType::smallWhite() );
            while ( path.width() > pathArea.width ) {
                const auto separator = breadcrumb.find( " / " );
                if ( separator == std::string::npos ) break;
                breadcrumb.erase( 0, separator + 3 );
                path.set( "... / " + breadcrumb, fheroes2::FontType::smallWhite() );
            }
            path.fitToOneRow( pathArea.width );
            path.draw( pathArea.x, pathArea.y, display );
            const bool fixedDateSort = browser.current() == 0 || browser.entry( browser.current() ).kind == SaveBrowser::Kind::Campaign;
            fheroes2::Text name( _( "Name" ), fheroes2::FontType::normalYellow() );
            name.draw( nameHeader.x + 5, nameHeader.y, display );
            fheroes2::Text date( fixedDateSort ? _( "Latest save v" ) : _( "Date v" ), fheroes2::FontType::normalYellow() );
            date.draw( dateHeader.x + 4, dateHeader.y, display );
            browser.canBack() ? backButton.enable() : backButton.disable();
            backButton.draw();
            const bool group = list.isSelected() && browser.entry( list.GetCurrent().id ).isGroup();
            window.renderTextAdaptedButtonSprite( actionButton, group ? _( "OPEN" ) : _( "LOAD" ), { 12, 10 }, fheroes2::StandardWindow::Padding::BOTTOM_LEFT );
            window.renderTextAdaptedButtonSprite( cancelButton, _( "CANCEL" ), { 12, 10 }, fheroes2::StandardWindow::Padding::BOTTOM_RIGHT );
            if ( !list.isSelected() ) actionButton.disable();
            actionButton.draw();
            list.Redraw();
            if ( rows.empty() ) {
                const fheroes2::Text empty( _( "No saved games." ), fheroes2::FontType::normalWhite() );
                empty.draw( listArea.x + ( listArea.width - empty.width() ) / 2, listArea.y + 20, display );
            }
            display.render( window.totalArea() );
        };
        render();
        auto & events = LocalEvent::Get();
        std::string result;
        while ( events.HandleEvents() ) {
            backButton.drawOnState( events.isMouseLeftButtonPressedAndHeldInArea( backButton.area() ) );
            actionButton.drawOnState( events.isMouseLeftButtonPressedAndHeldInArea( actionButton.area() ) );
            cancelButton.drawOnState( events.isMouseLeftButtonPressedAndHeldInArea( cancelButton.area() ) );
            if ( events.MouseClickLeft( cancelButton.area() ) ) break;
            const bool escape = Game::HotKeyPressEvent( Game::HotKeyEvent::DEFAULT_CANCEL );
            const bool goBack = escape || events.isKeyPressed( fheroes2::Key::KEY_LEFT ) || events.isKeyPressed( fheroes2::Key::KEY_BACKSPACE )
                                || ( backButton.isEnabled() && events.MouseClickLeft( backButton.area() ) );
            if ( goBack ) {
                const auto exited = browser.current();
                if ( browser.back() ) { refresh( exited ); render(); }
                else if ( escape ) break;
                continue;
            }
            const int previousSelection = list.getCurrentId();
            const bool processed = list.QueueEventProcessing();
            const bool activate = list.takeActivation() || events.MouseClickLeft( actionButton.area() )
                                  || Game::HotKeyPressEvent( Game::HotKeyEvent::DEFAULT_OKAY )
                                  || ( events.isKeyPressed( fheroes2::Key::KEY_RIGHT ) && list.isSelected() && browser.entry( list.GetCurrent().id ).isGroup() );
            if ( activate && list.isSelected() ) {
                const auto id = list.GetCurrent().id;
                if ( browser.entry( id ).file ) { result = browser.entry( id ).file->filename; break; }
                if ( browser.open( id ) ) refresh( std::nullopt );
                render();
                continue;
            }
            if ( Game::HotKeyPressEvent( Game::HotKeyEvent::DEFAULT_DELETE ) && list.isSelected() && browser.entry( list.GetCurrent().id ).file ) {
                const auto filename = browser.entry( list.GetCurrent().id ).file->filename;
                const std::string question = std::string( _( "Delete this save?" ) ) + "\n\n" + System::GetFileName( filename );
                if ( fheroes2::showStandardTextMessage( _( "Warning" ), question, Dialog::YES | Dialog::NO ) == Dialog::YES && System::Unlink( filename ) ) {
                    browser.erase( filename ); refresh( std::nullopt );
                }
                render(); continue;
            }
            if ( processed || previousSelection != list.getCurrentId() || list.IsNeedRedraw() ) render();
        }
        return result;
    }
}
