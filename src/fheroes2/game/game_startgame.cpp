/***************************************************************************
 *   fheroes2: https://github.com/ihhub/fheroes2                           *
 *   Copyright (C) 2019 - 2026                                             *
 *                                                                         *
 *   Free Heroes2 Engine: http://sourceforge.net/projects/fheroes2         *
 *   Copyright (C) 2009 by Andrey Afletdinov <fheroes2@gmail.com>          *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 *   This program is distributed in the hope that it will be useful,       *
 *   but WITHOUT ANY WARRANTY; without even the implied warranty of        *
 *   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the         *
 *   GNU General Public License for more details.                          *
 *                                                                         *
 *   You should have received a copy of the GNU General Public License     *
 *   along with this program; if not, write to the                         *
 *   Free Software Foundation, Inc.,                                       *
 *   59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.             *
 ***************************************************************************/

#include "game.h" // IWYU pragma: associated

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <memory>
#include <ostream>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "ai_planner.h"
#include "army.h"
#include "audio.h"
#include "audio_manager.h"
#include "battle_only.h"
#include "castle.h"
#include "color.h"
#include "cursor.h"
#include "dialog.h"
#include "difficulty.h"
#include "direction.h"
#include "game_assets.h"
#include "game_auto_playtest.h"
#include "game_delays.h"
#include "game_exit.h"
#include "game_hotkeys.h"
#include "game_interface.h" // IWYU pragma: associated
#include "game_online.h"
#include "game_io.h"
#include "game_mode.h"
#include "game_over.h"
#include "heroes.h"
#include "icn.h"
#include "image.h"
#include "interface_base.h"
#include "interface_buttons.h"
#include "interface_cpanel.h"
#include "interface_gamearea.h"
#include "interface_icons.h"
#include "interface_radar.h"
#include "interface_status.h"
#include "kingdom.h"
#include "localevent.h"
#include "logging.h"
#include "m82.h"
#include "maps.h"
#include "maps_fileinfo.h"
#include "maps_tiles.h"
#include "maps_tiles_helper.h"
#include "math_base.h"
#include "monster.h"
#include "mp2.h"
#include "mus.h"
#include "players.h"
#include "resource.h"
#include "screen.h"
#include "settings.h"
#include "timing.h"
#include "tools.h"
#include "translations.h"
#include "ui_dialog.h"
#include "ui_language.h"
#include "ui_text.h"
#include "ui_tool.h"
#include "week.h"
#include "world.h"

namespace
{
    bool SortPlayers( const Player * player1, const Player * player2 )
    {
        return ( player1->isControlHuman() && !player2->isControlHuman() )
               || ( ( player1->isControlHuman() == player2->isControlHuman() ) && ( player1->GetColor() < player2->GetColor() ) );
    }

    // Get colors value of players to use in fog directions update.
    // For human allied AI returns colors of this alliance, for hostile AI - colors of all human players and their allies.
    PlayerColorsSet hotSeatAIFogColors( const Player * player )
    {
        assert( player != nullptr );

        // This function should be called when AI makes a move.
        assert( world.GetKingdom( player->GetColor() ).GetControl() == CONTROL_AI );

        const PlayerColorsSet humanColors = Players::HumanColors();
        // Check if the current AI player is a friend of any of human players to fully show his move and revealed map,
        // otherwise his revealed map will not be shown - instead of it we will show the revealed map by all human players.
        const bool isFriendlyAI = Players::isFriends( player->GetColor(), humanColors );

        if ( isFriendlyAI || player->isAIAutoControlMode() ) {
            // Fully update fog directions for allied AI players in Hot Seat mode as the previous move could be done by opposing player.
            return player->GetFriends();
        }

        // If AI is hostile for all human players then fully update fog directions for all human players to see enemy AI hero move on tiles with
        // discovered fog.

        PlayerColorsSet friendColors = 0;

        for ( const PlayerColor color : PlayerColorsVector( humanColors ) ) {
            const Player * humanPlayer = Players::Get( color );
            if ( humanPlayer ) {
                friendColors |= humanPlayer->GetFriends();
            }
        }

        return friendColors;
    }

    void ShowNewWeekDialog()
    {
        // Restore the original music on exit
        const AudioManager::MusicRestorer musicRestorer;

        const bool isNewMonth = world.BeginMonth();

        AudioManager::PlayMusic( isNewMonth ? MUS::NEW_MONTH : MUS::NEW_WEEK, Music::PlaybackMode::PLAY_ONCE );

        auto [headerText, messageText] = [isNewMonth]() -> std::pair<std::string, std::string> {
            if ( isNewMonth ) {
                return { _( "New Month!" ), _( "Astrologers proclaim the Month of the %{name}." ) };
            }

            return { _( "New Week!" ), _( "Astrologers proclaim the Week of the %{name}." ) };
        }();

        const Week & week = world.GetWeekType();

        StringReplace( messageText, "%{name}", week.GetName() );
        messageText += "\n\n";

        std::unique_ptr<const fheroes2::MonsterDialogElement> monsterDialogElement;

        switch ( week.GetType() ) {
        case WeekName::MONSTERS: {
            const Monster monster( week.GetMonster() );
            assert( monster.isValid() );

            const uint32_t count = isNewMonth ? Castle::GetGrownMonthOf() : Castle::GetGrownWeekOf();
            assert( count > 0 );

            if ( isNewMonth ) {
                messageText += ( count == 100 ) ? _( "After regular growth, the population of %{monster} is doubled!" )
                                                : _n( "After regular growth, the population of %{monster} increases by %{count} percent!",
                                                      "After regular growth, the population of %{monster} increases by %{count} percent!", count );
            }
            else {
                messageText += _( "%{monster} growth +%{count}." );
            }

            StringReplaceWithLowercase( messageText, "%{monster}", monster.GetMultiName() );
            StringReplace( messageText, "%{count}", count );

            monsterDialogElement = std::make_unique<const fheroes2::MonsterDialogElement>( monster );

            break;
        }
        case WeekName::PLAGUE:
            messageText += _( "All populations are halved." );
            break;
        default:
            messageText += _( "All dwellings increase population." );
            break;
        }

        fheroes2::showStandardTextMessage( std::move( headerText ), std::move( messageText ), Dialog::OK,
                                           monsterDialogElement ? std::vector<const fheroes2::DialogElement *>{ monsterDialogElement.get() }
                                                                : std::vector<const fheroes2::DialogElement *>{} );
    }

    void ShowWarningLostTownsDialog()
    {
        const Kingdom & myKingdom = world.GetKingdom( Settings::Get().CurrentColor() );
        const uint32_t lostTownDays = myKingdom.GetLostTownDays();

        if ( lostTownDays == 1 ) {
            Game::DialogPlayers( myKingdom.GetColor(), _( "Beware!" ),
                                 _( "%{color} player, this is your last day to capture a town, or you will be banished from this land." ) );
        }
        else if ( lostTownDays > 0 && lostTownDays <= Game::GetLostTownDays() ) {
            std::string str = _( "%{color} player, you only have %{day} days left to capture a town, or you will be banished from this land." );
            StringReplace( str, "%{day}", lostTownDays );
            Game::DialogPlayers( myKingdom.GetColor(), _( "Beware!" ), str );
        }
    }
}

fheroes2::GameMode Game::StartBattleOnly()
{
    static Battle::Only battleOnlySetup;

    world.generateBattleOnlyMap( battleOnlySetup.terrainType() );

    bool reset = false;
    bool allowBackup = true;

    while ( battleOnlySetup.setup( allowBackup, reset ) ) {
        allowBackup = false;

        if ( reset ) {
            world.generateBattleOnlyMap( battleOnlySetup.terrainType() );
            battleOnlySetup.reset();
            reset = false;
            continue;
        }

        world.setUniformTerrain( battleOnlySetup.terrainType() );
        battleOnlySetup.StartBattle();
        break;
    }

    return fheroes2::GameMode::MAIN_MENU;
}

fheroes2::GameMode Game::StartGame()
{
    const Settings & conf = Settings::Get();

    // setup cursor
    const CursorRestorer cursorRestorer( true, Cursor::POINTER );

    if ( !conf.LoadedGameVersion() )
        GameOver::Result::Get().Reset();

    return Interface::AdventureMap::Get().StartGame();
}

void Game::DialogPlayers( const PlayerColor color, std::string title, std::string message )
{
    const Player * player = Players::Get( color );
    StringReplace( message, "%{color}", ( player ? player->GetName() : Color::String( color ) ) );

    const fheroes2::Sprite & border = Assets::getImage( ICN::BRCREST, 6 );
    fheroes2::Sprite sign = border;

    switch ( color ) {
    case PlayerColor::BLUE:
        fheroes2::Blit( Assets::getImage( ICN::BRCREST, 0 ), sign, 4, 4 );
        break;
    case PlayerColor::GREEN:
        fheroes2::Blit( Assets::getImage( ICN::BRCREST, 1 ), sign, 4, 4 );
        break;
    case PlayerColor::RED:
        fheroes2::Blit( Assets::getImage( ICN::BRCREST, 2 ), sign, 4, 4 );
        break;
    case PlayerColor::YELLOW:
        fheroes2::Blit( Assets::getImage( ICN::BRCREST, 3 ), sign, 4, 4 );
        break;
    case PlayerColor::ORANGE:
        fheroes2::Blit( Assets::getImage( ICN::BRCREST, 4 ), sign, 4, 4 );
        break;
    case PlayerColor::PURPLE:
        fheroes2::Blit( Assets::getImage( ICN::BRCREST, 5 ), sign, 4, 4 );
        break;
    default:
        // Did you add a new color? Add the logic for it!
        assert( 0 );
        break;
    }

    const fheroes2::CustomImageDialogElement imageUI( std::move( sign ) );
    fheroes2::showStandardTextMessage( std::move( title ), std::move( message ), Dialog::OK, { &imageUI } );
}

void Game::OpenCastleDialog( Castle & castle, bool updateFocus /* = true */, const bool renderBackgroundDialog /* = true */ )
{
    // setup cursor
    const CursorRestorer cursorRestorer( true, Cursor::POINTER );

    // Stop all sounds, but not the music - it will be replaced by the music of the castle
    AudioManager::stopSounds();

    const Settings & conf = Settings::Get();
    Kingdom & myKingdom = world.GetKingdom( conf.CurrentColor() );
    const VecCastles & myCastles = myKingdom.GetCastles();
    VecCastles::const_iterator it = std::find( myCastles.begin(), myCastles.end(), &castle );

    const size_t heroCountBefore = myKingdom.GetHeroes().size();

    assert( it != myCastles.end() );

    bool openConstructionWindow{ false };
    bool openMageGuildWindow{ false };
    Castle::CastleDialogReturnValue result = ( *it )->OpenDialog( openConstructionWindow, openMageGuildWindow, true, renderBackgroundDialog );

    while ( result != Castle::CastleDialogReturnValue::Close ) {
        switch ( result ) {
        case Castle::CastleDialogReturnValue::PreviousCastle:
        case Castle::CastleDialogReturnValue::PreviousConstructionWindow:
        case Castle::CastleDialogReturnValue::PreviousMageGuildWindow:
            if ( it == myCastles.begin() ) {
                it = myCastles.end();
            }
            --it;
            break;
        case Castle::CastleDialogReturnValue::NextCastle:
        case Castle::CastleDialogReturnValue::NextConstructionWindow:
        case Castle::CastleDialogReturnValue::NextMageGuildWindow:
            ++it;
            if ( it == myCastles.end() ) {
                it = myCastles.begin();
            }
            break;
        default:
            break;
        }

        assert( it != myCastles.end() );

        openConstructionWindow
            = ( result == Castle::CastleDialogReturnValue::PreviousConstructionWindow ) || ( result == Castle::CastleDialogReturnValue::NextConstructionWindow );

        openMageGuildWindow
            = ( result == Castle::CastleDialogReturnValue::PreviousMageGuildWindow ) || ( result == Castle::CastleDialogReturnValue::NextMageGuildWindow );

        result = ( *it )->OpenDialog( openConstructionWindow, openMageGuildWindow, false, renderBackgroundDialog );
    }

    // If Castle dialog background was not rendered than we have opened it from other dialog (Kingdom Overview)
    // and there is no need update Adventure map interface at this time.
    if ( renderBackgroundDialog ) {
        Interface::AdventureMap & adventureMapInterface = Interface::AdventureMap::Get();

        if ( heroCountBefore != myKingdom.GetHeroes().size() ) {
            // A hero could be recruited in the castle or a hero could be dismissed by opening hero's dialog
            // and switching to the other hero and dismissing this hero. We need to update the hero list scrollbar.
            // NOTICE: we can update the scrollbar only here - after exiting the castle screen not to interfere with castle screen image.
            adventureMapInterface.GetIconsPanel().resetIcons( ICON_HEROES );
        }

        if ( updateFocus ) {
            assert( it != myCastles.end() );

            // When exiting the castle, we must focus on it or on the hero visiting this castle.
            Heroes * heroInCastle = world.getTile( ( *it )->GetIndex() ).getHero();
            if ( heroInCastle == nullptr ) {
                adventureMapInterface.SetFocus( *it );
            }
            else {
                adventureMapInterface.SetFocus( heroInCastle, false );
            }
        }
        else {
            // If we don't update focus, we still have to restore environment sounds and terrain music theme
            restoreSoundsForCurrentFocus();
        }

        // The castle garrison can change
        adventureMapInterface.RedrawFocus();

        // Fade-in game screen only for 640x480 resolution.
        if ( fheroes2::Display::instance().isDefaultSize() ) {
            setDisplayFadeIn();
        }
    }
    else {
        // If we opened the castle dialog from other dialog, we have to restore environment sounds and terrain music theme instead of the castle's music theme
        restoreSoundsForCurrentFocus();
    }
}

void Game::OpenHeroesDialog( Heroes & hero, bool updateFocus, const bool renderBackgroundDialog, const bool disableDismiss /* = false */ )
{
    // setup cursor
    const CursorRestorer cursorRestorer( true, Cursor::POINTER );

    Interface::AdventureMap & adventureMapInterface = Interface::AdventureMap::Get();

    const VecHeroes & myHeroes = hero.GetKingdom().GetHeroes();
    VecHeroes::const_iterator it = std::find( myHeroes.begin(), myHeroes.end(), &hero );

    const bool isDefaultScreenSize = fheroes2::Display::instance().isDefaultSize();
    bool needFade = true;
    int result = Dialog::ZERO;

    while ( it != myHeroes.end() && result != Dialog::CANCEL ) {
        result = ( *it )->OpenDialog( Game::isViewOnlyMode(), needFade, disableDismiss || Game::isViewOnlyMode(), false, renderBackgroundDialog, false,
                                      fheroes2::getLanguageFromAbbreviation( Settings::Get().getGameLanguage() ) );

        if ( needFade ) {
            needFade = false;
        }

        switch ( result ) {
        case Dialog::PREV:
            if ( it == myHeroes.begin() ) {
                it = myHeroes.end();
            }
            --it;
            break;

        case Dialog::NEXT:
            ++it;
            if ( it == myHeroes.end() ) {
                it = myHeroes.begin();
            }
            break;

        case Dialog::DISMISS:
            AudioManager::PlaySound( M82::KILLFADE );

            ( *it )->ShowPath( false );

            // Check if this dialog is not opened from the other dialog and we will be exiting to the Adventure map.
            if ( renderBackgroundDialog ) {
                // Redraw Adventure map with hidden hero path.
                adventureMapInterface.redraw( Interface::REDRAW_GAMEAREA );

                // Fade-in game screen only for 640x480 resolution.
                if ( isDefaultScreenSize ) {
                    fheroes2::fadeInDisplay();
                }

                ( *it )->FadeOut();
                updateFocus = true;
            }

            ( *it )->Dismiss( 0 );
            it = myHeroes.end();

            result = Dialog::CANCEL;
            break;

        case Dialog::CANCEL:
            needFade = true;
            break;

        default:
            break;
        }
    }

    // If Hero dialog background was not rendered than we have opened it from other dialog (Kingdom Overview or Castle dialog)
    // and there is no need update Adventure map interface at this time.
    if ( renderBackgroundDialog ) {
        if ( updateFocus ) {
            if ( it != myHeroes.end() ) {
                adventureMapInterface.SetFocus( *it, false );
            }
            else {
                adventureMapInterface.ResetFocus( GameFocus::HEROES, false );
            }
        }
        // The hero's army can change
        adventureMapInterface.RedrawFocus();

        // Fade-in game screen only for 640x480 resolution.
        if ( needFade && renderBackgroundDialog && isDefaultScreenSize ) {
            setDisplayFadeIn();
        }
    }
}

int Interface::AdventureMap::GetCursorFocusCastle( const Castle & castle, const Maps::Tile & tile )
{
    switch ( tile.getMainObjectType() ) {
    case MP2::OBJ_NON_ACTION_CASTLE:
    case MP2::OBJ_CASTLE: {
        const Castle * otherCastle = world.getCastle( tile.GetCenter() );

        if ( otherCastle ) {
            return otherCastle->GetColor() == castle.GetColor() ? Cursor::CASTLE : Cursor::POINTER;
        }

        break;
    }

    case MP2::OBJ_HERO: {
        const Heroes * hero = tile.getHero();

        if ( hero ) {
            return hero->GetColor() == castle.GetColor() ? Cursor::HEROES : Cursor::POINTER;
        }

        break;
    }

    default:
        break;
    }

    return Cursor::POINTER;
}

int Interface::AdventureMap::GetCursorFocusShipmaster( const Heroes & hero, const Maps::Tile & tile )
{
    const bool isWater = tile.isWater();

    switch ( tile.getMainObjectType() ) {
    case MP2::OBJ_NON_ACTION_CASTLE:
    case MP2::OBJ_CASTLE: {
        const Castle * castle = world.getCastle( tile.GetCenter() );

        if ( castle ) {
            if ( tile.getMainObjectType() == MP2::OBJ_NON_ACTION_CASTLE && isWater && tile.isPassableFrom( Direction::CENTER, true, false, hero.GetColor() ) ) {
                return Cursor::DistanceThemes( Cursor::CURSOR_HERO_BOAT, hero.getNumOfTravelDays( tile.GetIndex() ) );
            }

            return hero.GetColor() == castle->GetColor() ? Cursor::CASTLE : Cursor::POINTER;
        }

        break;
    }

    case MP2::OBJ_HERO: {
        const Heroes * otherHero = tile.getHero();

        if ( otherHero ) {
            if ( !otherHero->isShipMaster() ) {
                return hero.GetColor() == otherHero->GetColor() ? Cursor::HEROES : Cursor::POINTER;
            }

            if ( otherHero->GetCenter() == hero.GetCenter() ) {
                return Cursor::HEROES;
            }

            if ( hero.GetColor() == otherHero->GetColor() ) {
                return Cursor::DistanceThemes( Cursor::CURSOR_HERO_MEET, hero.getNumOfTravelDays( tile.GetIndex() ) );
            }

            if ( hero.isFriends( otherHero->GetColor() ) ) {
                return Cursor::POINTER;
            }

            return Cursor::DistanceThemes( Cursor::CURSOR_HERO_FIGHT, hero.getNumOfTravelDays( tile.GetIndex() ) );
        }

        break;
    }

    // Some map editors allow to place monsters on water tiles
    case MP2::OBJ_MONSTER:
        return isWater ? Cursor::DistanceThemes( Cursor::CURSOR_HERO_FIGHT, hero.getNumOfTravelDays( tile.GetIndex() ) ) : Cursor::POINTER;

    default:
        if ( isWater ) {
            if ( MP2::isWaterActionObject( tile.getMainObjectType() ) ) {
                return Cursor::DistanceThemes( Cursor::CURSOR_HERO_BOAT_ACTION, hero.getNumOfTravelDays( tile.GetIndex() ) );
            }

            if ( tile.isPassableFrom( Direction::CENTER, true, false, hero.GetColor() ) ) {
                return Cursor::DistanceThemes( Cursor::CURSOR_HERO_BOAT, hero.getNumOfTravelDays( tile.GetIndex() ) );
            }
        }
        else {
            return Cursor::DistanceThemes( Cursor::CURSOR_HERO_ANCHOR, hero.getNumOfTravelDays( tile.GetIndex() ) );
        }

        break;
    }

    return Cursor::POINTER;
}

int Interface::AdventureMap::_getCursorNoFocus( const Maps::Tile & tile )
{
    switch ( tile.getMainObjectType() ) {
    case MP2::OBJ_NON_ACTION_CASTLE:
    case MP2::OBJ_CASTLE: {
        const Castle * castle = world.getCastle( tile.GetCenter() );
        if ( castle && castle->GetColor() == Settings::Get().CurrentColor() ) {
            return Cursor::CASTLE;
        }
        break;
    }
    case MP2::OBJ_HERO: {
        const Heroes * hero = tile.getHero();
        if ( hero && hero->GetColor() == Settings::Get().CurrentColor() ) {
            return Cursor::HEROES;
        }
        break;
    }
    default:
        break;
    }

    return Cursor::POINTER;
}

int Interface::AdventureMap::GetCursorFocusHeroes( const Heroes & hero, const Maps::Tile & tile )
{
    if ( hero.Modes( Heroes::ENABLEMOVE ) ) {
        return Cursor::Get().Themes();
    }

    if ( hero.isShipMaster() ) {
        return GetCursorFocusShipmaster( hero, tile );
    }

    switch ( tile.getMainObjectType() ) {
    case MP2::OBJ_NON_ACTION_CASTLE:
    case MP2::OBJ_CASTLE: {
        const Castle * castle = world.getCastle( tile.GetCenter() );

        if ( castle ) {
            if ( tile.getMainObjectType() == MP2::OBJ_NON_ACTION_CASTLE ) {
                if ( tile.GetPassable() == 0 ) {
                    return ( hero.GetColor() == castle->GetColor() ) ? Cursor::CASTLE : Cursor::POINTER;
                }

                return Cursor::DistanceThemes( Maps::isTileUnderProtection( tile.GetIndex() ) ? Cursor::CURSOR_HERO_FIGHT : Cursor::CURSOR_HERO_MOVE,
                                               hero.getNumOfTravelDays( tile.GetIndex() ) );
            }

            if ( hero.GetIndex() == castle->GetIndex() ) {
                return hero.GetColor() == castle->GetColor() ? Cursor::CASTLE : Cursor::POINTER;
            }

            if ( hero.GetColor() == castle->GetColor() ) {
                return Cursor::DistanceThemes( Cursor::CURSOR_HERO_ACTION, hero.getNumOfTravelDays( castle->GetIndex() ) );
            }

            if ( hero.isFriends( castle->GetColor() ) ) {
                return Cursor::POINTER;
            }

            if ( castle->GetActualArmy().isValid() ) {
                return Cursor::DistanceThemes( Cursor::CURSOR_HERO_FIGHT, hero.getNumOfTravelDays( castle->GetIndex() ) );
            }

            return Cursor::DistanceThemes( Cursor::CURSOR_HERO_ACTION, hero.getNumOfTravelDays( castle->GetIndex() ) );
        }

        break;
    }

    case MP2::OBJ_HERO: {
        const Heroes * otherHero = tile.getHero();

        if ( otherHero ) {
            if ( otherHero->GetCenter() == hero.GetCenter() ) {
                return Cursor::HEROES;
            }

            if ( hero.GetColor() == otherHero->GetColor() ) {
                if ( HotKeyHoldEvent( Game::HotKeyEvent::WORLD_QUICK_SELECT_HERO ) ) {
                    return Cursor::HEROES;
                }
                const int cursor = Cursor::DistanceThemes( Cursor::CURSOR_HERO_MEET, hero.getNumOfTravelDays( tile.GetIndex() ) );

                return cursor != Cursor::POINTER ? cursor : Cursor::HEROES;
            }

            if ( hero.isFriends( otherHero->GetColor() ) ) {
                return Cursor::POINTER;
            }

            return Cursor::DistanceThemes( Cursor::CURSOR_HERO_FIGHT, hero.getNumOfTravelDays( tile.GetIndex() ) );
        }
        break;
    }

    case MP2::OBJ_BOAT:
        return Cursor::DistanceThemes( Cursor::CURSOR_HERO_BOAT, hero.getNumOfTravelDays( tile.GetIndex() ) );

    default:
        if ( MP2::isInGameActionObject( tile.getMainObjectType() ) ) {
            const bool isProtected
                = ( Maps::isTileUnderProtection( tile.GetIndex() ) || ( !hero.isFriends( getColorFromTile( tile ) ) && isCaptureObjectProtected( tile ) ) );

            return Cursor::DistanceThemes( isProtected ? Cursor::CURSOR_HERO_FIGHT : Cursor::CURSOR_HERO_ACTION, hero.getNumOfTravelDays( tile.GetIndex() ) );
        }

        if ( tile.isPassableFrom( Direction::CENTER, hero.isShipMaster(), false, hero.GetColor() ) ) {
            return Cursor::DistanceThemes( Maps::isTileUnderProtection( tile.GetIndex() ) ? Cursor::CURSOR_HERO_FIGHT : Cursor::CURSOR_HERO_MOVE,
                                           hero.getNumOfTravelDays( tile.GetIndex() ) );
        }

        break;
    }

    return Cursor::POINTER;
}

void Interface::AdventureMap::updateCursor( const int32_t tileIndex )
{
    Cursor::Get().SetThemes( GetCursorTileIndex( tileIndex ) );
}

int Interface::AdventureMap::GetCursorTileIndex( int32_t dstIndex )
{
    if ( !Maps::isValidAbsIndex( dstIndex ) ) {
        return Cursor::POINTER;
    }

    const Maps::Tile & tile = world.getTile( dstIndex );

    if ( tile.isFog( Settings::Get().CurrentColor() ) ) {
        // Simultaneous turns: a stop in unexplored territory is allowed. The hero walks as far towards it as the explored map allows and goes on
        // when his steps uncover more of it.
        const Settings & conf = Settings::Get();
        if ( GetFocusType() == GameFocus::HEROES && conf.isSimultaneousTurnsEnabled() && !conf.IsGameType( Game::TYPE_HOTSEAT ) && !GetFocusHeroes()->isShipMaster() ) {
            return Cursor::CURSOR_HERO_MOVE;
        }

        return Cursor::POINTER;
    }

    switch ( GetFocusType() ) {
    case GameFocus::HEROES:
        return GetCursorFocusHeroes( *GetFocusHeroes(), tile );

    case GameFocus::CASTLE:
        return GetCursorFocusCastle( *GetFocusCastle(), tile );

    case GameFocus::UNSEL:
        return _getCursorNoFocus( tile );

    default:
        break;
    }

    return Cursor::POINTER;
}

fheroes2::GameMode Interface::AdventureMap::StartGame()
{
    Settings & conf = Settings::Get();

    const bool isAutoPlaytest{ conf.IsGameType( Game::TYPE_AUTO_PLAYTEST ) };
    const bool isAutoPlaytestAnimationEnabled{ fheroes2::AutoPlaytest::instance().isAnimationEnabled() };

    const bool isHotSeatGame = conf.IsGameType( Game::TYPE_HOTSEAT );
    const bool isNetworkGame = Online::isNetworkGame();

    // An online game: the guest swaps in a new snapshot every day, which comes back here without a fade between the days.
    const bool isNetworkReload = Online::isReloadingForNextDay();
    Online::setReloadingForNextDay( false );

    if ( isNetworkGame ) {
        Online::assignColors();

        if ( Online::localColor() == PlayerColor::NONE ) {
            fheroes2::showStandardTextMessage( _( "Online game" ), _( "The colours of the players could not be set up for this online game." ), Dialog::OK );
            Online::leaveSession( "wrong map setup" );
            return fheroes2::GameMode::MAIN_MENU;
        }

        conf.SetCurrentColor( Online::localColor() );
    }
    else if ( !isHotSeatGame ) {
        // It is not a Hot Seat (multiplayer) game so we set current color to the only human player.
        conf.SetCurrentColor( static_cast<PlayerColor>( Players::HumanColors() ) );
    }

    reset();

    _radar.Build();
    _radar.SetHide( true );
    _iconsPanel.hideIcons( ICON_ANY );
    _statusPanel.Reset();

    // Prepare for render the whole game interface with adventure map filled with fog as it was not uncovered by 'updateMapFogDirections()'.
    redraw( REDRAW_GAMEAREA | REDRAW_RADAR | REDRAW_ICONS | REDRAW_BUTTONS | REDRAW_STATUS | REDRAW_BORDER );

    // In an online game the snapshot of every day is loaded like a save file, but it holds the state at the start of a day: the day has been started
    // by the host already and the player's turn begins normally.
    bool isLoadedFromSave = isNetworkGame ? false : conf.LoadedGameVersion();
    bool skipTurns = isLoadedFromSave;
    bool isNewDayAlreadyStarted = isNetworkGame && Online::isGuest();

    // Set need of fade-in of game screen.
    if ( !isNetworkReload ) {
        Game::setDisplayFadeIn();
    }

    GameOver::Result & gameResult = GameOver::Result::Get();
    fheroes2::GameMode res = fheroes2::GameMode::END_TURN;

    // Online game: how a wait for the other player ended, if it did not end well.
    Online::WaitResult networkEndReason = Online::WaitResult::DONE;

    std::vector<Player *> sortedPlayers = conf.GetPlayers().getVector();
    std::sort( sortedPlayers.begin(), sortedPlayers.end(), SortPlayers );
    if ( ( !isLoadedFromSave && !( isNetworkGame && world.CountDay() > 1 ) ) || world.CountDay() == 1 ) {
        // Clear fog around heroes, castles and mines for all players when starting a new map or if the save was done at the first day.
        for ( Player * player : sortedPlayers ) {
            world.ClearFog( player->GetColor() );

            if ( isAutoPlaytest ) {
                // Every player for auto playtest mode is set as human player controlled by AI.
                player->SetControl( CONTROL_HUMAN );
                player->setAIAutoControlMode( true );
            }
        }
    }

    if ( !isHotSeatGame ) {
        // Fully update fog directions if there will be only one human player.
        Interface::GameArea::updateMapFogDirections();
    }

    if ( isAutoPlaytest && !isAutoPlaytestAnimationEnabled ) {
        // Move the game area to the center of the map and render it once only. We don't need to render the fog again.
        _gameArea.SetCenter( fheroes2::Point{ world.w() / 2, world.h() / 2 } );
        _gameArea.redrawOnlyFog( fheroes2::Display::instance() );
    }

    while ( res == fheroes2::GameMode::END_TURN ) {
        if ( !isLoadedFromSave && !isNewDayAlreadyStarted ) {
            world.NewDay();
        }

        isNewDayAlreadyStarted = false;

        // Check if the game is over at the beginning of a new day
        res = gameResult.checkGameOver();

        if ( res != fheroes2::GameMode::CANCEL ) {
            break;
        }

        if ( isAutoPlaytest ) {
            auto & autoPlaytest = fheroes2::AutoPlaytest::instance();
            if ( static_cast<int32_t>( world.CountDay() ) > autoPlaytest.getMaxDaysInPlaythrough() ) {
                autoPlaytest.markTimeLimit();
                res = fheroes2::GameMode::MAIN_MENU;
                break;
            }

            Game::SetUpdateSoundsOnFocusUpdate( autoPlaytest.areEnvironmentSoundsEnabled() );
        }

        res = fheroes2::GameMode::END_TURN;

        if ( isNetworkGame ) {
            if ( Online::isHost() ) {
                if ( !Online::hostPublishDay() ) {
                    fheroes2::showStandardTextMessage( _( "Online game" ), _( "The game could not be sent to the other player." ), Dialog::OK );
                    res = fheroes2::GameMode::MAIN_MENU;
                    break;
                }
            }
            else {
                Online::guestBeginDay();
            }

            Online::autosaveIfWanted();
        }

        // Simultaneous turns (experimental, single human player only): the human plots routes, the computer players choose their routes,
        // and then all heroes walk together.
        bool isSimultaneousTurns = conf.isSimultaneousTurnsEnabled() && !isHotSeatGame;
        std::vector<Heroes *> simultaneousHeroes;
        PlayerColor simultaneousHumanColor = PlayerColor::NONE;
        std::set<PlayerColor> townPhaseDone;

        for ( const Player * player : sortedPlayers ) {
            assert( player != nullptr );

            if ( skipTurns ) {
                // Game saves can only be performed during a human player's turn (including when it is under temporary AI control
                // in the case of a debug build), and human players always go first in the turn queue. If we skipped all the human
                // players and still haven't found the current player, then something is clearly wrong here.
                if ( player->GetControl() == CONTROL_AI ) {
                    break;
                }

                if ( !player->isColor( conf.CurrentColor() ) ) {
                    continue;
                }
            }

            // Player with a color equal to conf.CurrentColor() has been found, there is no need for further skips
            skipTurns = false;

            // Online game: this computer plays only its own colour. The host also plays the computer players, the other human is on the other side.
            if ( isNetworkGame && ( Online::isGuest() ? player->GetColor() != Online::localColor() : Online::isRemoteColor( player->GetColor() ) ) ) {
                continue;
            }

            const PlayerColor playerColor = player->GetColor();
            Kingdom & kingdom = world.GetKingdom( playerColor );

            if ( kingdom.isPlay() ) {
                DEBUG_LOG( DBG_GAME, DBG_INFO, world.DateString() << ", color: " << Color::String( playerColor ) << ", resource: " << kingdom.GetFunds().String() )

                _radar.SetHide( true );
                _radar.SetRedraw( REDRAW_RADAR_CURSOR );

                switch ( kingdom.GetControl() ) {
                case CONTROL_HUMAN:
                    // Reset environment sounds and music theme at the beginning of the human turn
                    AudioManager::ResetAudio();

                    conf.SetCurrentColor( playerColor );

                    if ( isHotSeatGame ) {
                        // Move the area to the center of the map to avoid showing map borders.
                        _gameArea.SetCenter( fheroes2::Point{ world.w() / 2, world.h() / 2 } );

                        if ( conf.getInterfaceType() == InterfaceType::DYNAMIC && _isCurrentInterfaceEvil != conf.isEvilInterfaceEnabled() ) {
                            reset();
                        }

                        _iconsPanel.hideIcons( ICON_ANY );
                        _statusPanel.Reset();

                        // Fully update fog directions in Hot Seat mode to cover the map with fog on player change.
                        // TODO: Cover the Adventure map area with fog sprites without rendering the "Game Area" for player change.
                        Maps::updateFogDirectionsInArea( { 0, 0 }, { world.w(), world.h() }, 0 );

                        redraw( REDRAW_GAMEAREA | REDRAW_ICONS | REDRAW_BUTTONS | REDRAW_STATUS | REDRAW_BORDER );

                        validateFadeInAndRender();

                        // Reset the music after closing the dialog
                        const AudioManager::MusicRestorer musicRestorer;

                        AudioManager::PlayMusic( MUS::NEW_MONTH, Music::PlaybackMode::PLAY_ONCE );

                        Game::DialogPlayers( playerColor, "", _( "%{color} player's turn." ) );
                    }

                    kingdom.ActionBeforeTurn();

                    _iconsPanel.showIcons( ICON_ANY );
                    _iconsPanel.setRedraw();

                    res = HumanTurn( isLoadedFromSave );

                    // The player may have switched the option on or off during this turn.
                    isSimultaneousTurns = conf.isSimultaneousTurnsEnabled() && !isHotSeatGame;

                    if ( isSimultaneousTurns && res == fheroes2::GameMode::END_TURN ) {
                        simultaneousHumanColor = playerColor;

                        for ( Heroes * hero : kingdom.GetHeroes() ) {
                            simultaneousHeroes.push_back( hero );
                        }
                    }

                    // Skip resetting Audio after winning scenario because MUS::VICTORY should continue playing.
                    if ( res == fheroes2::GameMode::HIGHSCORES_STANDARD ) {
                        break;
                    }

                    // Reset environment sounds and music theme at the end of the human turn.
                    AudioManager::ResetAudio();

                    break;
                case CONTROL_AI:
                    // TODO: remove this temporary assertion
                    assert( res == fheroes2::GameMode::END_TURN );

                    Cursor::Get().SetThemes( Cursor::WAIT );

                    conf.SetCurrentColor( playerColor );

                    _statusPanel.Reset();

                    if ( player->isAIAutoControlMode() && ( !isAutoPlaytest || isAutoPlaytestAnimationEnabled ) ) {
                        // If player gave control to AI we show the radar image and update it fully at the start of player's turn.
                        _radar.SetHide( false );
                        _radar.SetRedraw( REDRAW_RADAR );

                        // We also update the state of castles and heroes to have better visibility of the kingdom state.
                        _iconsPanel.resetIcons( ICON_ANY );
                        _iconsPanel.showIcons( ICON_ANY );
                        _iconsPanel.setRedraw();
                    }
                    else {
                        _statusPanel.SetState( StatusType::STATUS_AITURN );
                    }

                    redraw( 0 );
                    validateFadeInAndRender();

                    // In Hot Seat mode there could be different alliances so we have to update fog directions for some cases.
                    if ( isHotSeatGame || ( isAutoPlaytest && isAutoPlaytestAnimationEnabled ) ) {
                        Maps::updateFogDirectionsInArea( { 0, 0 }, { world.w(), world.h() }, hotSeatAIFogColors( player ) );
                    }

                    if ( !isLoadedFromSave ) {
                        kingdom.ActionNewDayResourceUpdate( nullptr );
                    }

                    kingdom.ActionBeforeTurn();

#if defined( WITH_DEBUG )
                    if ( !isAutoPlaytest && !isLoadedFromSave && player->isAIAutoControlMode() && conf.isAutoSaveAtBeginningOfTurnEnabled() ) {
                        // This is a human player which gave control to AI so we need to do autosave here.
                        Game::AutoSave();
                    }
#endif

                    AI::Planner::Get().setDeferHeroMovement( isSimultaneousTurns );

                    res = AI::Planner::Get().KingdomTurn( kingdom );

                    AI::Planner::Get().setDeferHeroMovement( false );

                    if ( isSimultaneousTurns ) {
                        const std::vector<Heroes *> plannedHeroes = AI::Planner::Get().takeDeferredHeroes();

                        // A kingdom without any walking to do has finished the town part of its turn as well.
                        if ( plannedHeroes.empty() ) {
                            townPhaseDone.insert( playerColor );
                        }

                        for ( Heroes * hero : plannedHeroes ) {
                            simultaneousHeroes.push_back( hero );
                        }
                    }
                    // This function must return only game state related values.
                    assert( res != fheroes2::GameMode::CANCEL );

#if defined( WITH_DEBUG )
                    if ( !isAutoPlaytest && !isLoadedFromSave && player->isAIAutoControlMode() && !conf.isAutoSaveAtBeginningOfTurnEnabled() ) {
                        // This is a human player which gave control to AI so we need to do autosave here.
                        Game::AutoSave();
                    }
#endif
                    if ( isAutoPlaytest && kingdom.GetControl() != CONTROL_AI ) {
                        res = fheroes2::GameMode::MAIN_MENU;
                        break;
                    }

                    break;
                default:
                    // So far no other player type is supported so this should not happen.
                    assert( 0 );
                    break;
                }

                if ( res != fheroes2::GameMode::END_TURN ) {
                    break;
                }

                // Check if the game is over after each player's turn
                res = gameResult.checkGameOver();

                if ( res != fheroes2::GameMode::CANCEL ) {
                    break;
                }

                res = fheroes2::GameMode::END_TURN;
            }

            // Reset this after potential HumanTurn() call, but regardless of whether current kingdom
            // is vanquished - next alive kingdom should start a new day from scratch
            isLoadedFromSave = false;
        }

        if ( isNetworkGame && res == fheroes2::GameMode::END_TURN && !skipTurns ) {
            if ( Online::isGuest() ) {
                // The guest does not walk anything: it hands in its plan and receives the game after the day.
                conf.SetCurrentColor( Online::localColor() );

                const Online::WaitHooks waitHooks{ [this]() { redrawForWaiting(); }, [this]() { return viewOnlyTick(); } };

                const Online::WaitResult waitResult
                    = Online::guestSendPlanAndLoadNextDay( [this]( const std::vector<Online::WalkStep> & steps ) { return replayWalk( steps ); }, waitHooks );

                if ( waitResult == Online::WaitResult::DONE ) {
                    Online::setReloadingForNextDay( true );
                    res = fheroes2::GameMode::START_GAME;
                }
                else {
                    networkEndReason = waitResult;
                    res = waitResult == Online::WaitResult::QUIT ? fheroes2::GameMode::QUIT_GAME : fheroes2::GameMode::MAIN_MENU;
                }
            }
            else {
                // The computer players' turns changed the current colour: it is the host's again for the time of the wait.
                conf.SetCurrentColor( Online::localColor() );

                const Online::WaitHooks waitHooks{ [this]() { redrawForWaiting(); }, [this]() { return viewOnlyTick(); } };

                const Online::WaitResult waitResult = Online::hostCollectGuestPlans( waitHooks );

                if ( waitResult == Online::WaitResult::DONE ) {
                    for ( const PlayerColor remoteColor : Online::remoteColors() ) {
                        for ( Heroes * hero : world.GetKingdom( remoteColor ).GetHeroes() ) {
                            if ( std::find( simultaneousHeroes.begin(), simultaneousHeroes.end(), hero ) == simultaneousHeroes.end() ) {
                                simultaneousHeroes.push_back( hero );
                            }
                        }
                    }
                }
                else {
                    networkEndReason = waitResult;
                    res = waitResult == Online::WaitResult::QUIT ? fheroes2::GameMode::QUIT_GAME : fheroes2::GameMode::MAIN_MENU;
                }
            }
        }

        if ( isSimultaneousTurns && res == fheroes2::GameMode::END_TURN && !skipTurns ) {
            // All players have planned. Walk all heroes together; computer heroes that still have movement left plan again and continue.
            // How often the computer players may plan again during the walk depends on the difficulty (owner's decision): never on Easy and
            // Normal, once on Hard and Expert, twice on Impossible. Measured: planning again is what keeps them as strong as with normal turns.
            const int replanRounds = [difficulty = Game::getDifficulty()]() {
                switch ( difficulty ) {
                case Difficulty::HARD:
                case Difficulty::EXPERT:
                    return 1;
                case Difficulty::IMPOSSIBLE:
                    return 2;
                default:
                    return 0;
                }
            }();

            for ( int round = 0; round <= replanRounds && res == fheroes2::GameMode::END_TURN; ++round ) {
                if ( simultaneousHumanColor != PlayerColor::NONE ) {
                    conf.SetCurrentColor( simultaneousHumanColor );
                }

                res = runSimultaneousResolution( simultaneousHeroes );
                if ( res != fheroes2::GameMode::END_TURN || round == replanRounds ) {
                    break;
                }

                simultaneousHeroes.clear();

                for ( const Player * player : sortedPlayers ) {
                    Kingdom & aiKingdom = world.GetKingdom( player->GetColor() );
                    if ( !aiKingdom.isPlay() || aiKingdom.GetControl() != CONTROL_AI || townPhaseDone.count( player->GetColor() ) > 0 ) {
                        continue;
                    }

                    conf.SetCurrentColor( player->GetColor() );

                    AI::Planner::Get().setDeferHeroMovement( true );
                    AI::Planner::Get().setReplanningRound( true );

                    res = AI::Planner::Get().KingdomTurn( aiKingdom );

                    AI::Planner::Get().setReplanningRound( false );
                    AI::Planner::Get().setDeferHeroMovement( false );

                    const std::vector<Heroes *> plannedHeroes = AI::Planner::Get().takeDeferredHeroes();

                    if ( plannedHeroes.empty() ) {
                        townPhaseDone.insert( player->GetColor() );
                    }

                    for ( Heroes * hero : plannedHeroes ) {
                        simultaneousHeroes.push_back( hero );
                    }

                    if ( res != fheroes2::GameMode::END_TURN ) {
                        break;
                    }
                }

                if ( simultaneousHeroes.empty() ) {
                    break;
                }
            }

            // A computer player whose heroes still have plans after the last round does its town part of the turn now.
            for ( const Player * player : sortedPlayers ) {
                Kingdom & aiKingdom = world.GetKingdom( player->GetColor() );
                if ( res != fheroes2::GameMode::END_TURN || !aiKingdom.isPlay() || aiKingdom.GetControl() != CONTROL_AI || townPhaseDone.count( player->GetColor() ) > 0 ) {
                    continue;
                }

                conf.SetCurrentColor( player->GetColor() );

                AI::Planner::Get().setDeferHeroMovement( true );
                AI::Planner::Get().setReplanningRound( true );
                AI::Planner::Get().setForceTownPhase( true );

                res = AI::Planner::Get().KingdomTurn( aiKingdom );

                AI::Planner::Get().setForceTownPhase( false );
                AI::Planner::Get().setReplanningRound( false );
                AI::Planner::Get().setDeferHeroMovement( false );

                // Their plans were only needed for the town part, the heroes plan again the next day.
                AI::Planner::Get().takeDeferredHeroes();
            }

            if ( res == fheroes2::GameMode::END_TURN ) {
                // Check if the game is over after the heroes have moved
                const fheroes2::GameMode gameOverState = gameResult.checkGameOver();
                if ( gameOverState != fheroes2::GameMode::CANCEL ) {
                    res = gameOverState;
                }
            }
        }

        // Only used by the AI benchmark tool: writes the state of all kingdoms at the end of the day.
        if ( res == fheroes2::GameMode::END_TURN && !skipTurns ) {
            fheroes2::logAiBenchmarkDay();
        }

        // We went through all the players, but the current player from the save file is still not found,
        // something is clearly wrong here
        if ( skipTurns ) {
            DEBUG_LOG( DBG_GAME, DBG_WARN,
                       "the current player from the save file was not found"
                           << ", player color: " << Color::String( conf.CurrentColor() ) )

            res = fheroes2::GameMode::MAIN_MENU;
        }

        // Don't carry the current player color to the next turn.
        conf.SetCurrentColor( PlayerColor::NONE );
    }

    // If we are here, the res value should never be fheroes2::GameMode::END_TURN
    assert( res != fheroes2::GameMode::END_TURN );

    if ( isNetworkGame && !( res == fheroes2::GameMode::START_GAME && Online::isReloadingForNextDay() ) ) {
        // The online game is over for this player (or for both): tell the other one and close the link.
        if ( networkEndReason == Online::WaitResult::PEER_LEFT ) {
            const std::string text = Online::peerLeftText();
            fheroes2::showStandardTextMessage( _( "Online game" ), text.empty() ? std::string( _( "The other player has left the game." ) ) : text, Dialog::OK );
        }

        Online::leaveSession( networkEndReason == Online::WaitResult::DONE ? std::string( _( "The game is over." ) ) : std::string( _( "The other player left the game." ) ) );
    }

    if ( !( isNetworkGame && res == fheroes2::GameMode::START_GAME ) ) {
        Game::setDisplayFadeIn();
    }

    // Do not use fade-out effect when exiting to Highscores screen as in this case name input dialog will be rendered next
    // or when running in auto playtest mode. Between the days of an online game the screen stays as it is.
    if ( res != fheroes2::GameMode::HIGHSCORES_STANDARD && !isAutoPlaytest && !( isNetworkGame && res == fheroes2::GameMode::START_GAME ) ) {
        fheroes2::fadeOutDisplay();
    }

    return res;
}

namespace
{
    // A route through unexplored ground assumes free land. Once the map is uncovered the next step of the route may turn out to lead onto ground the hero
    // cannot enter: then the route has to be planned again.
    bool isFrontStepPassable( const Heroes & hero )
    {
        const Route::Path & path = hero.GetPath();
        if ( path.empty() ) {
            return false;
        }

        const int direction = path.GetFrontDirection();
        const int32_t from = hero.GetIndex();

        if ( !Maps::isValidDirection( from, direction ) ) {
            return false;
        }

        const Maps::Tile & fromTile = world.getTile( from );
        const Maps::Tile & toTile = world.getTile( Maps::GetDirectionIndex( from, direction ) );

        return fromTile.isPassableTo( direction ) && toTile.isPassableFrom( Direction::Reflect( direction ), hero.isShipMaster(), true, hero.GetColor() );
    }

    // Simultaneous turns: other heroes move while a hero follows a route planned earlier, so the map may have changed in between (a boat appeared, a rival
    // hero or a monster moved into the way). Returns false if the next step of the route should not be taken any more.
    bool isNextStepStillValid( const Heroes & hero )
    {
        const Route::Path & path = hero.GetPath();
        if ( path.empty() ) {
            return false;
        }

        const Maps::Tile & tile = world.getTile( path.GetFrontIndex() );
        const MP2::MapObjectType type = tile.getMainObjectType();

        // A hero on a boat can never board another boat.
        if ( type == MP2::OBJ_BOAT && hero.isShipMaster() ) {
            return false;
        }

        // A route of the computer player ends at the first object it wants to visit. If something new has appeared before the end of the route, the
        // computer player plans again.
        if ( hero.isControlAI() && !Online::isRemoteColor( hero.GetColor() ) && path.size() > 1 && ( MP2::isNeedStayFront( type ) || hero.isShipMaster() != tile.isWater() ) ) {
            return false;
        }

        return true;
    }
}

fheroes2::GameMode Interface::AdventureMap::runSimultaneousResolution( const std::vector<Heroes *> & heroes )
{
    // Online game: the heroes of the other human walk as if a computer player owned them (their routes were plotted already).
    const Online::RemoteAsComputer remoteAsComputer;

    std::vector<Heroes *> walkers;

    for ( Heroes * hero : heroes ) {
        if ( hero != nullptr && hero->isActive() && hero->GetPath().isValidForMovement() && hero->MayStillMove( false, true ) ) {
            hero->SetMove( true );
            walkers.push_back( hero );
        }
    }

    if ( walkers.empty() ) {
        for ( Heroes * hero : heroes ) {
            if ( hero != nullptr ) {
                hero->clearHolds();
            }
        }

        return fheroes2::GameMode::END_TURN;
    }

    Cursor::Get().SetThemes( Cursor::WAIT );

    const Settings & conf = Settings::Get();

    LocalEvent & le = LocalEvent::Get();
    GameOver::Result & gameResult = GameOver::Result::Get();
    fheroes2::Display & display = fheroes2::Display::instance();

    bool isAnyHeroMoving = true;
    size_t tick = 0;
    std::vector<uint32_t> credits( walkers.size(), 0 );

    // Neutral monsters the human player could not see when the turn was passed. A hero who is about to run into one of them asks the player whether to fight.
    std::set<int32_t> hiddenMonsters;
    {
        const PlayerColor humanColor = conf.CurrentColor();
        const int32_t tileCount = world.w() * world.h();

        for ( int32_t index = 0; index < tileCount; ++index ) {
            const Maps::Tile & tile = world.getTile( index );

            if ( tile.getMainObjectType() == MP2::OBJ_MONSTER && tile.isFog( humanColor ) ) {
                hiddenMonsters.insert( index );
            }
        }
    }

    std::set<int32_t> acceptedFights;
    std::set<const Heroes *> heroesAcceptedFight;

    // Returns false if the player chose to stop in front of monsters that were hidden when the turn was passed.
    const auto confirmHiddenFight = [this, &hiddenMonsters, &acceptedFights, &heroesAcceptedFight, &display]( Heroes & hero ) {
        if ( hiddenMonsters.empty() || !hero.isControlHuman() ) {
            return true;
        }

        const Maps::Indexes guards = Maps::getMonstersProtectingTile( hero.GetPath().GetFrontIndex() );

        int32_t monsterIndex = -1;
        for ( const int32_t guard : guards ) {
            if ( hiddenMonsters.count( guard ) > 0 && acceptedFights.count( guard ) == 0 ) {
                monsterIndex = guard;
                break;
            }
        }

        if ( monsterIndex < 0 ) {
            return true;
        }

        const Maps::Tile & monsterTile = world.getTile( monsterIndex );
        const Army monsterArmy( monsterTile );
        const Troop * troop = monsterArmy.GetFirstValid();
        if ( troop == nullptr ) {
            return true;
        }

        const double heroStrength = std::max( 1.0, hero.GetArmy().GetStrength() );
        const double ratio = monsterArmy.GetStrength() / heroStrength;

        std::string danger;
        if ( ratio < 0.35 ) {
            danger = _( "They look like an easy fight." );
        }
        else if ( ratio < 0.8 ) {
            danger = _( "They look like a fair fight." );
        }
        else if ( ratio < 1.5 ) {
            danger = _( "They look like a hard fight." );
        }
        else {
            danger = _( "They look like a very dangerous fight." );
        }

        std::string message = _( "%{hero} has found %{monsters} ahead that nobody had seen before. %{danger}\n\nYes: fight them and carry on.\nNo: stop here and keep the remaining movement for tomorrow." );
        StringReplace( message, "%{hero}", hero.GetName() );
        StringReplace( message, "%{monsters}", Army::SizeString( troop->GetCount() ) + " " + troop->GetMultiName() );
        StringReplace( message, "%{danger}", danger );

        _gameArea.SetCenter( hero.GetCenter() );
        redraw( REDRAW_GAMEAREA | REDRAW_STATUS );
        display.render();

        const CursorRestorer cursorRestorer( true, Cursor::POINTER );

        if ( fheroes2::showStandardTextMessage( _( "Monsters in the fog" ), std::move( message ), Dialog::YES | Dialog::NO ) == Dialog::YES ) {
            acceptedFights.insert( monsterIndex );
            heroesAcceptedFight.insert( &hero );
            return true;
        }

        hero.stopBeforeFight();
        return false;
    };

    while ( isAnyHeroMoving ) {
        if ( !le.HandleEvents( false, true ) ) {
            if ( Game::processExitEvent() == fheroes2::GameMode::QUIT_GAME ) {
                return fheroes2::GameMode::QUIT_GAME;
            }
        }

        isAnyHeroMoving = false;

        // One step for every hero. The hero who goes first changes with every step, so nobody is always first or last. A hero that steps onto a tile
        // occupied by a rival hero attacks it, as in the normal game.
        ++tick;

        std::vector<Heroes *> stepping;

        for ( size_t walkerNumber = 0; walkerNumber < walkers.size(); ++walkerNumber ) {
            Heroes * hero = walkers[( walkerNumber + tick ) % walkers.size()];

            if ( !hero->isActive() ) {
                continue;
            }

            if ( !hero->isMoveEnabled() ) {
                hero->SetMove( false );
                continue;
            }

            const size_t heroNumber = ( walkerNumber + tick ) % walkers.size();

            // A wait plotted by the player: the hero stands still for this step
            if ( hero->consumeHoldHere() ) {
                credits[heroNumber] = 0;
                isAnyHeroMoving = true;
                continue;
            }

            // A step over difficult ground takes more than one round
            if ( !Route::advanceStepClock( credits[heroNumber], hero->GetPath().GetFrontPenalty() ) ) {
                isAnyHeroMoving = true;
                continue;
            }

            // The planned steps must start where the hero stands. If they do not (the object of an earlier stop was gone and the hero walked onto
            // its tile), the rest of the plan is wrong. The hero stops and plans again later.
            if ( hero->GetPath().GetFrontFrom() != hero->GetIndex() ) {
                hero->GetPath().Reset();
                hero->SetMove( false );
                continue;
            }

            if ( ( !hero->isControlAI() || Online::isRemoteColor( hero->GetColor() ) ) && !isFrontStepPassable( *hero ) ) {
                // The route was planned through ground that was not known. Plan it again from here.
                hero->replanWaypointPath();

                if ( !hero->GetPath().isValidForMovement() || !isFrontStepPassable( *hero ) ) {
                    hero->GetPath().Reset();
                    hero->SetMove( false );
                }
                else {
                    isAnyHeroMoving = true;
                }

                continue;
            }

            if ( !isNextStepStillValid( *hero ) ) {
                hero->GetPath().Reset();
                hero->SetMove( false );
                continue;
            }

            if ( !confirmHiddenFight( *hero ) ) {
                continue;
            }

            stepping.push_back( hero );
        }

        // Online games: where the heroes of this round start, to record where they got to
        std::vector<int32_t> stepStart;
        for ( const Heroes * hero : stepping ) {
            stepStart.push_back( hero->GetIndex() );
        }

        // The steps of this round. Heroes the human player can see walk with the normal walking animation, all at the same time; the others jump.
        const fheroes2::GameMode stepResult = [&]() {
            const auto finishStep = [&]( Heroes & hero ) {
                if ( hero.isAction() ) {
                    hero.ResetAction();

                    const fheroes2::GameMode gameState = gameResult.checkGameOver();
                    if ( gameState != fheroes2::GameMode::CANCEL ) {
                        return gameState;
                    }
                }

                // The hero ends every step on the standing frame, so the next step starts with the checks of a fresh step (is the next tile still free?)
                if ( hero.isActive() && hero.GetSpriteIndex() >= 0 && hero.GetSpriteIndex() < 45 ) {
                    hero.SetSpriteIndex( hero.GetSpriteIndex() - hero.GetSpriteIndex() % 9 );
                }

                // The player agreed to fight monsters that were hidden: after a won fight the hero carries on along his route
                if ( hero.isActive() && !hero.isMoveEnabled() && heroesAcceptedFight.erase( &hero ) > 0 && hero.GetPath().isValidForMovement()
                     && hero.MayStillMove( false, true ) ) {
                    hero.SetMove( true );
                }

                if ( hero.isActive() && hero.isMoveEnabled() ) {
                    isAnyHeroMoving = true;
                }
                else if ( hero.isActive() ) {
                    hero.SetMove( false );
                }

                return fheroes2::GameMode::CANCEL;
            };

            const bool isAnimationWanted = conf.HeroesMoveSpeed() != 10 && !conf.IsGameType( Game::TYPE_AUTO_PLAYTEST );
            const PlayerColor humanColor = conf.CurrentColor();

            std::vector<Heroes *> animated;
            std::vector<Heroes *> jumping;

            std::set<int32_t> targetTiles;

            for ( Heroes * hero : stepping ) {
                const int32_t target = hero->GetPath().GetFrontIndex();
                const bool isSeen = !world.getTile( hero->GetIndex() ).isFog( humanColor ) || !world.getTile( target ).isFog( humanColor );

                // Two heroes must not walk onto the same tile at the same time: the second one steps after the animation and meets or fights the first
                if ( isAnimationWanted && isSeen && targetTiles.insert( target ).second ) {
                    animated.push_back( hero );
                }
                else {
                    jumping.push_back( hero );
                }
            }

            int animationFrames = 0;

            while ( !animated.empty() ) {
                if ( !le.HandleEvents( false, true ) ) {
                    if ( Game::processExitEvent() == fheroes2::GameMode::QUIT_GAME ) {
                        return fheroes2::GameMode::QUIT_GAME;
                    }
                }

                // A step takes at most a few dozen frames. If an animation does not end, the hero jumps instead so the game can never freeze here.
                if ( ++animationFrames > 120 ) {
                    for ( Heroes * hero : animated ) {
                        jumping.push_back( hero );
                    }

                    animated.clear();
                    break;
                }

                for ( auto it = animated.begin(); it != animated.end(); ) {
                    Heroes * hero = *it;

                    if ( !hero->isActive() ) {
                        it = animated.erase( it );
                        continue;
                    }

                    const bool isStepMade = hero->Move( false );

                    if ( isStepMade || !hero->isActive() || !hero->isMoveEnabled() ) {
                        const fheroes2::GameMode gameState = finishStep( *hero );
                        if ( gameState != fheroes2::GameMode::CANCEL ) {
                            return gameState;
                        }

                        it = animated.erase( it );
                    }
                    else {
                        ++it;
                    }
                }

                if ( Heroes * focusHero = GetFocusHeroes(); focusHero != nullptr && focusHero->isActive() ) {
                    _gameArea.SetCenter( focusHero->GetCenter() );
                    _gameArea.ShiftCenter( focusHero->getCurrentPixelOffset() );
                }

                redraw( REDRAW_GAMEAREA );
                display.render();

                fheroes2::delayforMs( 20 );
            }

            for ( Heroes * hero : jumping ) {
                if ( !hero->isActive() ) {
                    continue;
                }

                hero->Move( true );

                const fheroes2::GameMode gameState = finishStep( *hero );
                if ( gameState != fheroes2::GameMode::CANCEL ) {
                    return gameState;
                }
            }

            return fheroes2::GameMode::CANCEL;
        }();

        if ( stepResult != fheroes2::GameMode::CANCEL ) {
            return stepResult;
        }

        for ( size_t i = 0; i < stepping.size(); ++i ) {
            if ( stepping[i]->isActive() ) {
                Online::recordWalkStep( stepping[i]->GetID(), stepStart[i], stepping[i]->GetIndex() );
            }
        }

        Online::nextWalkRound();

        // The selected hero may have been defeated during this step. The selection moves to another hero (or a castle), otherwise the screen would be
        // drawn for a hero that is gone.
        if ( GetFocusType() == GameFocus::UNSEL || ( GetFocusHeroes() != nullptr && !GetFocusHeroes()->isActive() ) ) {
            ResetFocus( GameFocus::HEROES, true );

            setRedraw( REDRAW_BUTTONS );
        }

        if ( Heroes * focusHero = GetFocusHeroes(); focusHero != nullptr && focusHero->isActive() ) {
            _gameArea.SetCenter( focusHero->GetCenter() );
        }

        // The computer-only benchmark runs without drawing anything.
        if ( !conf.IsGameType( Game::TYPE_AUTO_PLAYTEST ) || fheroes2::AutoPlaytest::instance().isAnimationEnabled() ) {
            redraw( REDRAW_GAMEAREA | REDRAW_STATUS | REDRAW_RADAR );
            display.render();

            fheroes2::delayforMs( 150 );
        }
    }

    // Waits that were not needed (the route ended first) do not carry over to the next turn
    for ( Heroes * hero : heroes ) {
        if ( hero != nullptr ) {
            hero->clearHolds();
        }
    }

    return fheroes2::GameMode::END_TURN;
}

void Interface::AdventureMap::redrawForWaiting()
{
    _radar.SetHide( false );
    _statusPanel.Reset();

    redraw( REDRAW_GAMEAREA | REDRAW_RADAR | REDRAW_ICONS | REDRAW_BUTTONS | REDRAW_STATUS | REDRAW_BORDER );
}

bool Interface::AdventureMap::viewOnlyTick()
{
    const Settings & conf = Settings::Get();
    LocalEvent & le = LocalEvent::Get();

    bool isChanged = false;

    // The objects of the map move
    if ( Game::validateAnimationDelay( Game::DelayType::MAPS_DELAY ) ) {
        Game::updateAdventureMapAnimationIndex();
        _gameArea.SetRedraw();
        isChanged = true;
    }

    // Scrolling the map with the cursor at the edge of the screen
    if ( fheroes2::Cursor::isFocusActive() && conf.ScrollSpeed() != SCROLL_SPEED_NONE ) {
        int scrollDirection = SCROLL_NONE;

        if ( isScrollLeft( le.getMouseCursorPos() ) ) {
            scrollDirection |= SCROLL_LEFT;
        }
        else if ( isScrollRight( le.getMouseCursorPos() ) ) {
            scrollDirection |= SCROLL_RIGHT;
        }
        if ( isScrollTop( le.getMouseCursorPos() ) ) {
            scrollDirection |= SCROLL_TOP;
        }
        else if ( isScrollBottom( le.getMouseCursorPos() ) ) {
            scrollDirection |= SCROLL_BOTTOM;
        }

        if ( !_gameArea.isFastScrollEnabled() && _gameArea.mouseIndicatesFastScroll( le.getMouseCursorPos() ) ) {
            _gameArea.setFastScrollStatus( true );
        }

        if ( scrollDirection != SCROLL_NONE && _gameArea.isFastScrollEnabled() ) {
            _gameArea.SetScroll( scrollDirection );
        }
    }

    if ( _gameArea.NeedScroll() && Game::validateAnimationDelay( Game::DelayType::SCROLL_DELAY ) ) {
        _gameArea.Scroll();
        isChanged = true;
    }

    const PlayerColor myColor = conf.CurrentColor();

    // The radar moves the map. The icons panel lists the heroes and towns: a double click looks at one of them.
    // (The panels read the mouse themselves, as in a normal turn: a click is used up when it is read, so it must not be read here first.)
    if ( le.isMouseCursorPosInArea( _radar.GetRect() ) ) {
        _radar.QueueEventProcessing();
        isChanged = true;
    }
    else if ( le.isMouseCursorPosInArea( _iconsPanel.GetRect() ) ) {
        _iconsPanel.queueEventProcessing();
        isChanged = true;
    }
    else if ( le.MouseClickLeft( _gameArea.GetROI() ) ) {
        // A hero or town of the player on the map: look at it
        const int32_t tileIndex = _gameArea.GetValidTileIdFromPoint( le.getMouseCursorPos() );

        if ( tileIndex >= 0 ) {
            Heroes * hero = world.getTile( tileIndex ).getHero();
            Castle * castle = world.getCastleEntrance( Maps::GetPoint( tileIndex ) );

            if ( hero != nullptr && hero->GetColor() == myColor ) {
                Game::OpenHeroesDialog( *hero, false, true );
                isChanged = true;
            }
            else if ( castle != nullptr && castle->GetColor() == myColor ) {
                Game::OpenCastleDialog( *castle, false, true );
                isChanged = true;
            }
        }
    }

    if ( isChanged ) {
        // The dialogs may have changed the cursor and the panels
        Cursor::Get().SetThemes( Cursor::POINTER );
    }

    return isChanged;
}

bool Interface::AdventureMap::replayWalk( const std::vector<Online::WalkStep> & steps )
{
    if ( steps.empty() ) {
        return true;
    }

    const Online::ReplayScope replayScope;

    const Settings & conf = Settings::Get();
    LocalEvent & le = LocalEvent::Get();
    fheroes2::Display & display = fheroes2::Display::instance();

    const PlayerColor myColor = conf.CurrentColor();
    const bool isAnimationWanted = conf.HeroesMoveSpeed() != 10;

    Cursor::Get().SetThemes( Cursor::WAIT );

    // The steps are grouped by round: all heroes of a round move at the same time
    std::map<uint32_t, std::vector<const Online::WalkStep *>> rounds;
    for ( const Online::WalkStep & step : steps ) {
        rounds[step.tick].push_back( &step );
    }

    std::set<Heroes *> movedHeroes;

    const auto placeHero = []( Heroes & hero, const int32_t index ) {
        const int32_t oldIndex = hero.GetIndex();
        if ( oldIndex >= 0 && world.getTile( oldIndex ).getHero() == &hero ) {
            world.getTile( oldIndex ).setHero( nullptr );
        }

        // A hero of the guest's old copy of the map may still stand on the tile (he was beaten there during the day): he goes first.
        if ( Heroes * other = world.getTile( index ).getHero(); other != nullptr && other != &hero ) {
            world.getTile( index ).setHero( nullptr );
        }

        hero.SetIndex( index );
        world.getTile( index ).setHero( &hero );
    };

    const auto finishStep = []( Heroes & hero ) {
        // The hero ends every step on the standing frame
        if ( hero.isActive() && hero.GetSpriteIndex() >= 0 && hero.GetSpriteIndex() < 45 ) {
            hero.SetSpriteIndex( hero.GetSpriteIndex() - hero.GetSpriteIndex() % 9 );
        }

        hero.SetMove( false );
        hero.GetPath().Reset();
    };

    for ( const auto & [tick, roundSteps] : rounds ) {
        std::vector<Heroes *> animated;
        std::vector<Heroes *> jumping;
        std::set<int32_t> targetTiles;

        for ( const Online::WalkStep * step : roundSteps ) {
            if ( !Heroes::isValidId( step->heroId ) ) {
                continue;
            }

            Heroes * hero = world.GetHeroes( step->heroId );
            if ( hero == nullptr || !hero->isActive() || !Maps::isValidAbsIndex( step->from ) || !Maps::isValidAbsIndex( step->to ) ) {
                continue;
            }

            movedHeroes.insert( hero );

            // Whatever happened before, the hero starts the step where the host's hero did
            if ( hero->GetIndex() != step->from ) {
                placeHero( *hero, step->from );
            }

            const int direction = Maps::GetDirection( step->from, step->to );
            if ( direction == Direction::UNKNOWN || !Maps::isValidDirection( step->from, direction ) || Maps::GetDirectionIndex( step->from, direction ) != step->to ) {
                // Not a step to a neighbouring tile (a gate, a teleport): the hero is simply there
                placeHero( *hero, step->to );
                continue;
            }

            // A tile that is occupied by a hero on this copy of the map cannot be stepped on: the hero is simply there afterwards.
            if ( Heroes * other = world.getTile( step->to ).getHero(); other != nullptr && other != hero ) {
                placeHero( *hero, step->to );
                continue;
            }

            // The cost of the step does not matter here (the new day replaces everything); it must not stop the hero.
            hero->GetPath().setPath( { Route::Step( step->to, step->from, direction, 0 ) } );
            hero->SetMove( true );

            const bool isSeen = !world.getTile( step->from ).isFog( myColor ) || !world.getTile( step->to ).isFog( myColor );

            if ( isAnimationWanted && isSeen && targetTiles.insert( step->to ).second ) {
                animated.push_back( hero );
            }
            else {
                jumping.push_back( hero );
            }
        }

        int animationFrames = 0;

        while ( !animated.empty() ) {
            if ( !le.HandleEvents( false, true ) ) {
                if ( Game::processExitEvent() == fheroes2::GameMode::QUIT_GAME ) {
                    return false;
                }
            }

            // A step takes a few dozen frames at most. If it does not end, the hero jumps so this can never freeze.
            if ( ++animationFrames > 120 ) {
                for ( Heroes * hero : animated ) {
                    jumping.push_back( hero );
                }

                animated.clear();
                break;
            }

            for ( auto it = animated.begin(); it != animated.end(); ) {
                Heroes * hero = *it;

                const bool isStepMade = hero->Move( false );

                if ( isStepMade || !hero->isActive() || !hero->isMoveEnabled() ) {
                    finishStep( *hero );
                    it = animated.erase( it );
                }
                else {
                    ++it;
                }
            }

            // The camera follows one of the player's own heroes, else the first hero that moves
            Heroes * cameraHero = nullptr;
            for ( Heroes * hero : animated ) {
                if ( hero->GetColor() == myColor ) {
                    cameraHero = hero;
                    break;
                }
            }

            if ( cameraHero == nullptr && !animated.empty() ) {
                cameraHero = animated.front();
            }

            if ( cameraHero != nullptr && cameraHero->isActive() ) {
                _gameArea.SetCenter( cameraHero->GetCenter() );
                _gameArea.ShiftCenter( cameraHero->getCurrentPixelOffset() );
            }

            redraw( REDRAW_GAMEAREA );
            display.render();

            fheroes2::delayforMs( 20 );
        }

        for ( Heroes * hero : jumping ) {
            if ( hero->isActive() ) {
                hero->Move( true );
                finishStep( *hero );
            }
        }

        redraw( REDRAW_GAMEAREA | REDRAW_RADAR );
        display.render();

        fheroes2::delayforMs( 120 );
    }

    for ( Heroes * hero : movedHeroes ) {
        finishStep( *hero );
    }

    Cursor::Get().SetThemes( Cursor::POINTER );

    return true;
}

fheroes2::GameMode Interface::AdventureMap::HumanTurn( const bool isLoadedFromSave )
{
    if ( isLoadedFromSave ) {
        updateFocus();
    }
    else {
        ResetFocus( GameFocus::FIRSTHERO, false );
    }

    _radar.SetHide( false );
    _statusPanel.Reset();
    _gameArea.SetUpdateCursor();

    const Settings & conf = Settings::Get();
    if ( conf.IsGameType( Game::TYPE_HOTSEAT ) ) {
        // TODO: Cache fog directions for all Human players in array to not perform full update at every turn start.

        // Fully update fog directions at the start of player's move in Hot Seat mode as the previous move could be done by opposing player.
        Interface::GameArea::updateMapFogDirections();
    }

    redraw( REDRAW_GAMEAREA | REDRAW_RADAR | REDRAW_ICONS | REDRAW_BUTTONS | REDRAW_STATUS | REDRAW_BORDER );

    validateFadeInAndRender();

    Kingdom & myKingdom = world.GetKingdom( conf.CurrentColor() );

    if ( !isLoadedFromSave ) {
        if ( 1 < world.CountWeek() && world.BeginWeek() ) {
            ShowNewWeekDialog();
        }

        myKingdom.ActionNewDayResourceUpdate( []( const EventDate & event, const Funds & funds ) {
            const auto & language = Settings::Get().getCurrentMapInfo().getSupportedLanguage();

            if ( funds.GetValidItemsCount() ) {
                fheroes2::showResourceMessage( fheroes2::Text( event.title, fheroes2::FontType::normalYellow(), language ),
                                               fheroes2::Text( event.message, fheroes2::FontType::normalWhite(), language ), Dialog::OK, funds );
            }
            else if ( !event.message.empty() ) {
                const fheroes2::Text header( event.title, fheroes2::FontType::normalYellow(), language );
                const fheroes2::Text body( event.message, fheroes2::FontType::normalWhite(), language );
                fheroes2::showMessage( header, body, Dialog::OK );
            }
        } );

        // The amount of the kingdom resources has changed, the status panel needs to be updated
        redraw( REDRAW_STATUS );
        fheroes2::Display::instance().render();

        if ( conf.isAutoSaveAtBeginningOfTurnEnabled() ) {
            Game::AutoSave();
        }
    }

    GameOver::Result & gameResult = GameOver::Result::Get();

    // Check if the game is over at the beginning of each human-controlled player's turn
    fheroes2::GameMode res = gameResult.checkGameOver();

    const VecCastles & myCastles = myKingdom.GetCastles();
    if ( res == fheroes2::GameMode::CANCEL && myCastles.empty() ) {
        ShowWarningLostTownsDialog();
    }

    int fastScrollRepeatCount = 0;
    const int fastScrollStartThreshold = 2;

    bool isHeroMoving = false;
    bool stopHero = false;

    int heroAnimationFrameCount = 0;
    fheroes2::Point heroAnimationOffset;
    int heroAnimationSpriteId = 0;

    const std::vector<Game::DelayType> delayTypes = { Game::DelayType::CURRENT_HERO_DELAY, Game::DelayType::MAPS_DELAY };

    LocalEvent & le = LocalEvent::Get();
    Cursor & cursor = Cursor::Get();

    // Resets the cursor to a regular pointer and instructs the game area to update the cursor at the first opportunity
    const auto resetCursor = [this, &cursor]() {
        cursor.SetThemes( Cursor::POINTER );

        _gameArea.SetUpdateCursor();
    };

    // Resets the cursor to a regular pointer and instructs the game area to update the cursor at the first opportunity,
    // but only if the game area does not need to be scrolled
    const auto resetCursorIfNoNeedToScroll = [this, &resetCursor]() {
        if ( _gameArea.NeedScroll() ) {
            return;
        }

        resetCursor();
    };

    while ( res == fheroes2::GameMode::CANCEL ) {
        if ( !le.HandleEvents( Game::isDelayNeeded( delayTypes ), true ) ) {
            if ( Game::processExitEvent() == fheroes2::GameMode::QUIT_GAME ) {
                res = fheroes2::GameMode::QUIT_GAME;

                break;
            }

            continue;
        }

#if defined( WITH_DEBUG )
        {
            const Player * player = Players::Get( myKingdom.GetColor() );
            assert( player != nullptr );

            // Control has just been transferred to AI, end the turn immediately
            if ( player->isAIAutoControlMode() ) {
                return fheroes2::GameMode::END_TURN;
            }
        }
#endif

        // Pending timer events
        _statusPanel.TimerEventProcessing();

        if ( isHeroMoving ) {
            // Hero is moving, set the appropriate cursor
            cursor.SetThemes( Cursor::WAIT );

            // If the hero is currently moving, pressing any key or mouse button should stop him. No other actions are possible at this time.
            if ( le.isAnyKeyPressed() || le.MouseClickLeft() || le.isMouseRightButtonPressed() ) {
                stopHero = true;
            }
        }
        else {
            // Hotkeys
            if ( le.isAnyKeyPressed() ) {
                // Adventure map control
                if ( HotKeyPressEvent( Game::HotKeyEvent::GLOBAL_APP_QUIT ) || HotKeyPressEvent( Game::HotKeyEvent::DEFAULT_CANCEL ) ) {
                    res = Game::processExitEvent();
                }
                else if ( HotKeyPressEvent( Game::HotKeyEvent::WORLD_END_TURN ) ) {
                    res = EventEndTurn();
                }
                else if ( HotKeyPressEvent( Game::HotKeyEvent::WORLD_NEXT_HERO ) ) {
                    EventNextHero();
                }
                else if ( HotKeyPressEvent( Game::HotKeyEvent::WORLD_NEXT_TOWN ) ) {
                    EventNextTown();
                }
                else if ( HotKeyPressEvent( Game::HotKeyEvent::MAIN_MENU_NEW_GAME ) ) {
                    res = EventNewGame();
                }
                else if ( HotKeyPressEvent( Game::HotKeyEvent::WORLD_SAVE_GAME ) ) {
                    EventSaveGame();
                }
                else if ( HotKeyPressEvent( Game::HotKeyEvent::WORLD_QUICK_SAVE ) ) {
                    if ( !Game::QuickSave() ) {
                        fheroes2::showStandardTextMessage( "", _( "There was an issue during saving." ), Dialog::OK );
                    }
                }
                else if ( HotKeyPressEvent( Game::HotKeyEvent::MAIN_MENU_LOAD_GAME ) ) {
                    res = EventLoadGame();
                }
                else if ( HotKeyPressEvent( Game::HotKeyEvent::WORLD_FILE_OPTIONS ) ) {
                    res = EventFileDialog();
                }
                else if ( HotKeyPressEvent( Game::HotKeyEvent::WORLD_ADVENTURE_OPTIONS ) ) {
                    res = EventAdventureDialog();
                }
                else if ( HotKeyPressEvent( Game::HotKeyEvent::WORLD_SYSTEM_OPTIONS ) ) {
                    EventSystemDialog();
                }
                else if ( HotKeyPressEvent( Game::HotKeyEvent::WORLD_PUZZLE_MAP ) ) {
                    EventPuzzleMaps();
                }
                else if ( HotKeyPressEvent( Game::HotKeyEvent::WORLD_SCENARIO_INFORMATION ) ) {
                    res = EventScenarioInformation();
                }
                else if ( HotKeyPressEvent( Game::HotKeyEvent::WORLD_CAST_SPELL ) ) {
                    EventCastSpell();
                }
                else if ( HotKeyPressEvent( Game::HotKeyEvent::WORLD_KINGDOM_SUMMARY ) ) {
                    EventKingdomInfo();
                }
                else if ( HotKeyPressEvent( Game::HotKeyEvent::WORLD_VIEW_WORLD ) ) {
                    EventViewWorld();
                }
                else if ( HotKeyPressEvent( Game::HotKeyEvent::WORLD_TOGGLE_CONTROL_PANEL ) ) {
                    EventSwitchShowControlPanel();
                }
                else if ( HotKeyPressEvent( Game::HotKeyEvent::WORLD_TOGGLE_RADAR ) ) {
                    EventSwitchShowRadar();
                }
                else if ( HotKeyPressEvent( Game::HotKeyEvent::WORLD_TOGGLE_BUTTONS ) ) {
                    EventSwitchShowButtons();
                }
                else if ( HotKeyPressEvent( Game::HotKeyEvent::WORLD_TOGGLE_STATUS ) ) {
                    EventSwitchShowStatus();
                }
                else if ( HotKeyPressEvent( Game::HotKeyEvent::WORLD_TOGGLE_ICONS ) ) {
                    EventSwitchShowIcons();
                }
                else if ( HotKeyPressEvent( Game::HotKeyEvent::WORLD_START_HERO_MOVEMENT ) ) {
                    res = EventHeroMovement();
                }
                else if ( HotKeyPressEvent( Game::HotKeyEvent::WORLD_DIG_ARTIFACT ) ) {
                    res = EventDigArtifact();
                }
                else if ( HotKeyPressEvent( Game::HotKeyEvent::WORLD_SLEEP_HERO ) ) {
                    EventSwitchHeroSleeping();
                }
                // Hero movement control
                else if ( HotKeyPressEvent( Game::HotKeyEvent::WORLD_LEFT ) ) {
                    EventKeyArrowPress( Direction::LEFT );
                }
                else if ( HotKeyPressEvent( Game::HotKeyEvent::WORLD_RIGHT ) ) {
                    EventKeyArrowPress( Direction::RIGHT );
                }
                else if ( HotKeyPressEvent( Game::HotKeyEvent::WORLD_UP ) ) {
                    EventKeyArrowPress( Direction::TOP );
                }
                else if ( HotKeyPressEvent( Game::HotKeyEvent::WORLD_DOWN ) ) {
                    EventKeyArrowPress( Direction::BOTTOM );
                }
                else if ( HotKeyPressEvent( Game::HotKeyEvent::WORLD_UP_LEFT ) ) {
                    EventKeyArrowPress( Direction::TOP_LEFT );
                }
                else if ( HotKeyPressEvent( Game::HotKeyEvent::WORLD_UP_RIGHT ) ) {
                    EventKeyArrowPress( Direction::TOP_RIGHT );
                }
                else if ( HotKeyPressEvent( Game::HotKeyEvent::WORLD_DOWN_LEFT ) ) {
                    EventKeyArrowPress( Direction::BOTTOM_LEFT );
                }
                else if ( HotKeyPressEvent( Game::HotKeyEvent::WORLD_DOWN_RIGHT ) ) {
                    EventKeyArrowPress( Direction::BOTTOM_RIGHT );
                }
                // Adventure map scrolling control
                else if ( HotKeyPressEvent( Game::HotKeyEvent::WORLD_SCROLL_LEFT ) ) {
                    if ( !_gameArea.isDragScroll() && conf.ScrollSpeed() != SCROLL_SPEED_NONE ) {
                        _gameArea.SetScroll( SCROLL_LEFT );
                    }
                }
                else if ( HotKeyPressEvent( Game::HotKeyEvent::WORLD_SCROLL_RIGHT ) ) {
                    if ( !_gameArea.isDragScroll() && conf.ScrollSpeed() != SCROLL_SPEED_NONE ) {
                        _gameArea.SetScroll( SCROLL_RIGHT );
                    }
                }
                else if ( HotKeyPressEvent( Game::HotKeyEvent::WORLD_SCROLL_UP ) ) {
                    if ( !_gameArea.isDragScroll() && conf.ScrollSpeed() != SCROLL_SPEED_NONE ) {
                        _gameArea.SetScroll( SCROLL_TOP );
                    }
                }
                else if ( HotKeyPressEvent( Game::HotKeyEvent::WORLD_SCROLL_DOWN ) ) {
                    if ( !_gameArea.isDragScroll() && conf.ScrollSpeed() != SCROLL_SPEED_NONE ) {
                        _gameArea.SetScroll( SCROLL_BOTTOM );
                    }
                }
                // Default action
                else if ( HotKeyPressEvent( Game::HotKeyEvent::WORLD_DEFAULT_ACTION ) ) {
                    res = EventDefaultAction();
                }
                // Open the focused object (hero or castle)
                else if ( HotKeyPressEvent( Game::HotKeyEvent::WORLD_OPEN_FOCUS ) ) {
                    EventOpenFocus();
                }
                else if ( HotKeyHoldEvent( Game::HotKeyEvent::WORLD_QUICK_SELECT_HERO ) ) {
                    const int32_t index = _gameArea.GetValidTileIdFromPoint( le.getMouseCursorPos() );

                    // This tells us that this is a hero owned by the current player and that they can meet, so we switch to the helmet cursor.
                    if ( cursor.Themes() == Cursor::CURSOR_HERO_MEET ) {
                        cursor.SetThemes( GetCursorTileIndex( index ) );
                    }

                    if ( le.MouseClickLeft() ) {
                        EventSwitchFocusedHero( index );
                    }
                }
            }

            if ( res != fheroes2::GameMode::CANCEL ) {
                break;
            }

            const bool isHiddenInterface = conf.isHideInterfaceEnabled();

            // When processing events in the "no interface" mode, care should be taken about the order in which events are handled by different
            // UI elements, since they may overlap. The order of their rendering on the screen is as follows: the status panel is the topmost,
            // followed by the buttons panel, followed by the icons panel, followed by the radar, followed by the control panel, and under all
            // of them there is a game area. It is necessary to process events in exactly the same order in which all these UI elements overlap.
            //
            // When the mouse is captured by any UI element, events should not be handled by other UI elements.
            //
            // Mouse is captured by the status panel
            if ( _statusPanel.isMouseCaptured() ) {
                resetCursor();

                _statusPanel.QueueEventProcessing();
            }
            // Mouse is captured by the buttons panel
            else if ( _buttonsPanel.isMouseCaptured() ) {
                resetCursor();

                res = _buttonsPanel.queueEventProcessing();
            }
            // Mouse is captured by the icons panel
            else if ( _iconsPanel.isMouseCaptured() ) {
                resetCursor();

                _iconsPanel.queueEventProcessing();
            }
            // Mouse is captured by radar
            else if ( _radar.isMouseCaptured() ) {
                resetCursor();

                _radar.QueueEventProcessing();
            }
            // Mouse is captured by the game area for scrolling by dragging
            else if ( _gameArea.isDragScroll() ) {
                _gameArea.QueueEventProcessing();
            }
            else {
                if ( fheroes2::Cursor::isFocusActive() && conf.ScrollSpeed() != SCROLL_SPEED_NONE ) {
                    int scrollDirection = SCROLL_NONE;

                    if ( isScrollLeft( le.getMouseCursorPos() ) ) {
                        scrollDirection |= SCROLL_LEFT;
                    }
                    else if ( isScrollRight( le.getMouseCursorPos() ) ) {
                        scrollDirection |= SCROLL_RIGHT;
                    }
                    if ( isScrollTop( le.getMouseCursorPos() ) ) {
                        scrollDirection |= SCROLL_TOP;
                    }
                    else if ( isScrollBottom( le.getMouseCursorPos() ) ) {
                        scrollDirection |= SCROLL_BOTTOM;
                    }

                    if ( scrollDirection != SCROLL_NONE && _gameArea.isFastScrollEnabled() ) {
                        if ( Game::validateAnimationDelay( Game::DelayType::SCROLL_START_DELAY ) && fastScrollRepeatCount < fastScrollStartThreshold ) {
                            ++fastScrollRepeatCount;
                        }

                        if ( fastScrollRepeatCount >= fastScrollStartThreshold ) {
                            _gameArea.SetScroll( scrollDirection );
                        }
                    }
                    else {
                        fastScrollRepeatCount = 0;
                    }
                }
                else {
                    fastScrollRepeatCount = 0;
                }

                // Re-enable fast scrolling if the cursor movement indicates the need
                if ( !_gameArea.isFastScrollEnabled() && _gameArea.mouseIndicatesFastScroll( le.getMouseCursorPos() ) ) {
                    _gameArea.setFastScrollStatus( true );
                }

                // Cursor is over the status panel
                if ( ( !isHiddenInterface || conf.ShowStatus() ) && le.isMouseCursorPosInArea( _statusPanel.GetRect() ) ) {
                    resetCursorIfNoNeedToScroll();

                    _statusPanel.QueueEventProcessing();
                }
                // Cursor is over the buttons panel
                else if ( ( !isHiddenInterface || conf.ShowButtons() ) && le.isMouseCursorPosInArea( _buttonsPanel.GetRect() ) ) {
                    resetCursorIfNoNeedToScroll();

                    res = _buttonsPanel.queueEventProcessing();
                }
                // Cursor is over the icons panel
                else if ( ( !isHiddenInterface || conf.ShowIcons() ) && le.isMouseCursorPosInArea( _iconsPanel.GetRect() ) ) {
                    resetCursorIfNoNeedToScroll();

                    _iconsPanel.queueEventProcessing();
                }
                // Cursor is over the radar
                else if ( ( !isHiddenInterface || conf.ShowRadar() ) && le.isMouseCursorPosInArea( _radar.GetRect() ) ) {
                    resetCursorIfNoNeedToScroll();

                    _radar.QueueEventProcessing();
                }
                // Cursor is over the control panel
                else if ( isHiddenInterface && conf.ShowControlPanel() && le.isMouseCursorPosInArea( _controlPanel.GetArea() ) ) {
                    resetCursorIfNoNeedToScroll();

                    res = _controlPanel.QueueEventProcessing();
                }
                else if ( !_gameArea.NeedScroll() ) {
                    // Cursor is over the game area
                    if ( le.isMouseCursorPosInArea( _gameArea.GetROI() ) ) {
                        _gameArea.QueueEventProcessing();
                    }
                    // Cursor is somewhere else
                    else {
                        resetCursor();
                    }
                }
            }

            if ( res != fheroes2::GameMode::CANCEL ) {
                break;
            }
        }

        // Animation of the hero's movement
        if ( Game::validateAnimationDelay( Game::DelayType::CURRENT_HERO_DELAY ) ) {
            Heroes * hero = GetFocusHeroes();

            if ( hero ) {
                bool resetHeroSprite = false;
                if ( heroAnimationFrameCount > 0 ) {
                    const int32_t heroMovementSkipValue = Game::HumanHeroAnimSpeedMultiplier();

                    _gameArea.ShiftCenter( { heroAnimationOffset.x * heroMovementSkipValue, heroAnimationOffset.y * heroMovementSkipValue } );
                    _gameArea.SetRedraw();

                    if ( heroAnimationOffset != fheroes2::Point() ) {
                        Game::EnvironmentSoundMixer();
                    }

                    heroAnimationFrameCount -= heroMovementSkipValue;
                    if ( ( heroAnimationFrameCount & 0x3 ) == 0 ) { // % 4
                        hero->SetSpriteIndex( heroAnimationSpriteId );

                        if ( heroAnimationFrameCount == 0 ) {
                            resetHeroSprite = true;
                        }
                        else {
                            ++heroAnimationSpriteId;
                        }
                    }
                    const int offsetStep = ( ( 4 - ( heroAnimationFrameCount & 0x3 ) ) & 0x3 ); // % 4
                    hero->SetOffset( { heroAnimationOffset.x * offsetStep, heroAnimationOffset.y * offsetStep } );
                }

                if ( heroAnimationFrameCount == 0 ) {
                    if ( resetHeroSprite ) {
                        hero->SetSpriteIndex( heroAnimationSpriteId - 1 );
                    }

                    if ( hero->isMoveEnabled() ) {
                        if ( hero->Move( 10 == conf.HeroesMoveSpeed() ) ) {
                            // Do not generate a frame as we are going to do it later.
                            Interface::AdventureMap::RedrawLocker redrawLocker( Interface::AdventureMap::Get() );

                            _gameArea.SetCenter( hero->GetCenter() );

                            if ( stopHero ) {
                                hero->SetMove( false );

                                stopHero = false;
                            }
                        }
                        else {
                            // Don't waste resources if there is no movement
                            if ( const fheroes2::Point movement( hero->MovementDirection() ); movement != fheroes2::Point() ) {
                                // Do not generate a frame as we are going to do it later.
                                Interface::AdventureMap::RedrawLocker redrawLocker( Interface::AdventureMap::Get() );

                                const int32_t heroMovementSkipValue = Game::HumanHeroAnimSpeedMultiplier();

                                heroAnimationOffset = movement;
                                _gameArea.ShiftCenter( movement );

                                heroAnimationFrameCount = 32 - heroMovementSkipValue;
                                heroAnimationSpriteId = hero->GetSpriteIndex();
                                if ( heroMovementSkipValue < 4 ) {
                                    hero->SetSpriteIndex( heroAnimationSpriteId - 1 );
                                    hero->SetOffset( { heroAnimationOffset.x * heroMovementSkipValue, heroAnimationOffset.y * heroMovementSkipValue } );
                                }
                                else {
                                    ++heroAnimationSpriteId;
                                }
                            }

                            _gameArea.SetRedraw();
                        }

                        // Update the hero's move status.
                        isHeroMoving = hero->isMoveEnabled();

                        if ( hero->isAction() ) {
                            // The action can not be performed while moving, only after the move is ended.
                            assert( !isHeroMoving );

                            // Check if the game is over after the hero's action.
                            res = gameResult.checkGameOver();

                            hero->ResetAction();
                        }

                        if ( !isHeroMoving ) {
                            // Reset the 'ENABLEMOVE' state on this loop to properly update the cursor in this frame and not in the next.
                            hero->SetMove( false );

                            // During the action and/or movement the adventure map and/or cursor position may have changed, so we should update the cursor image.
                            if ( Game::isFadeInNeeded() ) {
                                // Do not change cursor right now because fade-in is scheduled.
                                _gameArea.SetUpdateCursor();
                            }
                            else {
                                if ( le.isMouseCursorPosInArea( _gameArea.GetROI() ) ) {
                                    // We do not use '_gameArea.SetUpdateCursor()' here because we need to update the cursor before rendering the current frame
                                    // and '_gameArea.QueueEventProcessing()' was called earlier in this loop and will only be able to update the cursor in the
                                    // next loop for the next frame.
                                    cursor.SetThemes( GetCursorTileIndex( _gameArea.GetValidTileIdFromPoint( le.getMouseCursorPos() ) ) );
                                }
                                else {
                                    // When the cursor is not over the game area we use the Pointer cursor.
                                    resetCursor();
                                }
                            }
                        }
                    }
                    else {
                        hero->SetMove( false );

                        isHeroMoving = false;
                        stopHero = false;

                        _gameArea.SetUpdateCursor();
                    }
                }
            }
            else {
                isHeroMoving = false;
                stopHero = false;
            }
        }

        // Scrolling the game area
        if ( !isHeroMoving ) {
            if ( _gameArea.NeedScroll() && Game::validateAnimationDelay( Game::DelayType::SCROLL_DELAY ) ) {
                assert( !_gameArea.isDragScroll() );

                if ( isScrollLeft( le.getMouseCursorPos() ) || isScrollRight( le.getMouseCursorPos() ) || isScrollTop( le.getMouseCursorPos() )
                     || isScrollBottom( le.getMouseCursorPos() ) ) {
                    cursor.SetThemes( _gameArea.GetScrollCursor() );
                }

                _gameArea.Scroll();

                setRedraw( REDRAW_GAMEAREA | REDRAW_RADAR_CURSOR );
            }
            else if ( _gameArea.needDragScrollRedraw() || _gameArea.updateInertia() ) {
                setRedraw( REDRAW_GAMEAREA | REDRAW_RADAR_CURSOR );
            }
        }

        // Check that the kingdom is not vanquished yet (has at least one hero or castle).
        if ( res == fheroes2::GameMode::CANCEL && !myKingdom.isPlay() ) {
            res = fheroes2::GameMode::END_TURN;
        }

        // Render map only if the turn is not over.
        if ( res != fheroes2::GameMode::CANCEL ) {
            break;
        }

        // Map objects animation
        if ( Game::validateAnimationDelay( Game::DelayType::MAPS_DELAY ) ) {
            Game::updateAdventureMapAnimationIndex();

            _gameArea.SetRedraw();
        }

        if ( needRedraw() ) {
            redraw( 0 );

            // If this assertion blows up it means that we are holding a RedrawLocker lock for rendering which should not happen.
            assert( getRedrawMask() == 0 );

            validateFadeInAndRender();
        }
    }

    if ( res == fheroes2::GameMode::END_TURN ) {
        if ( GetFocusHeroes() ) {
            GetFocusHeroes()->ShowPath( false );

            setRedraw( REDRAW_GAMEAREA );
        }

        if ( myKingdom.isPlay() ) {
            // These warnings should be shown at the end of the turn
            if ( myCastles.empty() ) {
                const uint32_t lostTownDays = myKingdom.GetLostTownDays();

                if ( lostTownDays > Game::GetLostTownDays() ) {
                    Game::DialogPlayers(
                        conf.CurrentColor(), _( "Beware!" ),
                        _( "%{color} player, you have lost your last town. If you do not conquer another town in the next week, you will be eliminated." ) );
                }
                else if ( lostTownDays == 1 ) {
                    Game::DialogPlayers( conf.CurrentColor(), _( "Defeat!" ), _( "%{color} player, your heroes abandon you, and you are banished from this land." ) );
                }
            }

            if ( !conf.isAutoSaveAtBeginningOfTurnEnabled() ) {
                Game::AutoSave();
            }
        }
    }

    return res;
}

void Interface::AdventureMap::mouseCursorAreaClickLeft( const int32_t tileIndex )
{
    Heroes * focusedHero = GetFocusHeroes();
    assert( focusedHero == nullptr || !focusedHero->Modes( Heroes::ENABLEMOVE ) );

    const Maps::Tile & tile = world.getTile( tileIndex );

    switch ( Cursor::WithoutDistanceThemes( Cursor::Get().Themes() ) ) {
    case Cursor::HEROES: {
        Heroes * otherHero = tile.getHero();
        if ( otherHero == nullptr ) {
            break;
        }

        if ( focusedHero == nullptr || focusedHero != otherHero ) {
            SetFocus( otherHero, false );
            RedrawFocus();
        }
        else {
            Game::OpenHeroesDialog( *otherHero, true, true );
        }

        break;
    }

    case Cursor::CASTLE: {
        const MP2::MapObjectType objectType = tile.getMainObjectType();
        if ( MP2::OBJ_NON_ACTION_CASTLE != objectType && MP2::OBJ_CASTLE != objectType ) {
            break;
        }

        Castle * otherCastle = world.getCastle( tile.GetCenter() );
        if ( otherCastle == nullptr ) {
            break;
        }

        const Castle * focusedCastle = GetFocusCastle();

        if ( focusedCastle == nullptr || focusedCastle != otherCastle ) {
            SetFocus( otherCastle );
            RedrawFocus();
        }
        else {
            Game::OpenCastleDialog( *otherCastle );
        }

        break;
    }
    case Cursor::CURSOR_HERO_FIGHT:
    case Cursor::CURSOR_HERO_MOVE:
    case Cursor::CURSOR_HERO_BOAT:
    case Cursor::CURSOR_HERO_ANCHOR:
    case Cursor::CURSOR_HERO_MEET:
    case Cursor::CURSOR_HERO_ACTION:
    case Cursor::CURSOR_HERO_BOAT_ACTION: {
        if ( focusedHero == nullptr ) {
            break;
        }

        ShowPathOrStartMoveHero( focusedHero, tileIndex );

        break;
    }

    default:
        break;
    }
}

void Interface::AdventureMap::mouseCursorAreaPressRight( const int32_t tileIndex ) const
{
#ifndef NDEBUG
    const Heroes * focusedHero = GetFocusHeroes();
#endif
    assert( focusedHero == nullptr || !focusedHero->Modes( Heroes::ENABLEMOVE ) );

    const Settings & conf = Settings::Get();
    const Maps::Tile & tile = world.getTile( tileIndex );

    DEBUG_LOG( DBG_DEVEL, DBG_INFO, '\n' << tile.String() )

    if ( !IS_DEVEL() && tile.isFog( conf.CurrentColor() ) ) {
        Dialog::QuickInfo( tile );
    }
    else {
        switch ( tile.getMainObjectType() ) {
        case MP2::OBJ_NON_ACTION_CASTLE:
        case MP2::OBJ_CASTLE: {
            const Castle * castle = world.getCastle( tile.GetCenter() );

            if ( castle ) {
                Dialog::QuickInfo( *castle );
            }
            else {
                Dialog::QuickInfo( tile );
            }

            break;
        }

        case MP2::OBJ_HERO: {
            const Heroes * heroes = tile.getHero();

            if ( heroes ) {
                Dialog::QuickInfo( *heroes );
            }

            break;
        }

        default:
            Dialog::QuickInfo( tile );
            break;
        }
    }
}

void Interface::AdventureMap::mouseCursorAreaLongPressLeft( const int32_t tileIndex )
{
    EventSwitchFocusedHero( tileIndex );
}
