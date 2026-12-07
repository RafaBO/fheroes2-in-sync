/***************************************************************************
 *   fheroes2: https://github.com/ihhub/fheroes2                           *
 *   Copyright (C) 2019 - 2025                                             *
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

#include "interface_buttons.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <iterator>
#include <utility>
#include <cassert>

#include "dialog.h"
#include "game.h"
#include "game_interface.h"
#include "heroes.h"
#include "icn.h"
#include "interface_base.h"
#include "kingdom.h"
#include "localevent.h"
#include "mp2.h"
#include "route.h"
#include "screen.h"
#include "settings.h"
#include "translations.h"
#include "custom_adv_buttons_rgba.h"
#include "game_assets.h"
#include "image.h"
#include "ui_dialog.h"
#include "world.h"

namespace
{
    bool isSimultaneousPlanning()
    {
        const Settings & conf = Settings::Get();

        return conf.isSimultaneousTurnsEnabled() && !conf.IsGameType( Game::TYPE_HOTSEAT ) && !conf.IsGameType( Game::TYPE_AUTO_PLAYTEST );
    }

    // Builds a button picture: the original button with its picture wiped out and the owner's icon (36 x 36 RGBA, drawn inside the 28 x 28 face) put on it.
    // The pressed button shows the same icon one pixel lower and to the right.
    fheroes2::Sprite makeIconButton( const fheroes2::Sprite & original, const int32_t offset, const uint8_t * rgba )
    {
        fheroes2::Sprite result( original );

        const int32_t width = result.width();
        const int32_t height = result.height();
        if ( width < 12 || height < 12 ) {
            return result;
        }

        uint8_t * image = result.image();
        uint8_t * transform = result.singleLayer() ? nullptr : result.transform();

        const int32_t minX = 4 + offset;
        const int32_t minY = 4 + offset;
        const int32_t maxX = std::min( width - 4 + offset, width );
        const int32_t maxY = std::min( height - 4 + offset, height );

        std::array<int32_t, 256> histogram{};
        for ( int32_t y = minY; y < maxY; ++y ) {
            for ( int32_t x = minX; x < maxX; ++x ) {
                ++histogram[image[y * width + x]];
            }
        }

        const uint8_t background = static_cast<uint8_t>( std::distance( histogram.begin(), std::max_element( histogram.begin(), histogram.end() ) ) );

        for ( int32_t y = minY; y < maxY; ++y ) {
            for ( int32_t x = minX; x < maxX; ++x ) {
                image[y * width + x] = background;

                if ( transform != nullptr ) {
                    transform[y * width + x] = 0;
                }
            }
        }

        constexpr int32_t iconSize = 36;

        for ( int32_t y = 0; y < iconSize; ++y ) {
            for ( int32_t x = 0; x < iconSize; ++x ) {
                const uint8_t * pixel = rgba + ( y * iconSize + x ) * 4;
                if ( pixel[3] < 128 ) {
                    continue;
                }

                const int32_t px = x + offset;
                const int32_t py = y + offset;

                if ( px >= minX && px < maxX && py >= minY && py < maxY ) {
                    image[py * width + px] = fheroes2::GetColorId( pixel[0], pixel[1], pixel[2] );
                }
            }
        }

        return result;
    }

    fheroes2::Sprite makeHoldButton( const fheroes2::Sprite & original, const int32_t offset, const bool isEvilInterface )
    {
        return makeIconButton( original, offset, isEvilInterface ? kHaltButtonEvilIcon_rgba : kHaltButtonGoodIcon_rgba );
    }

    fheroes2::Sprite makeUndoButton( const fheroes2::Sprite & original, const int32_t offset, const bool isEvilInterface )
    {
        return makeIconButton( original, offset, isEvilInterface ? kUndoButtonEvilIcon_rgba : kUndoButtonGoodIcon_rgba );
    }
}

void Interface::ButtonsPanel::SavePosition()
{
    Settings & conf = Settings::Get();

    conf.SetPosButtons( GetRect().getPosition() );
    conf.Save( Settings::configFileName );
}

void Interface::ButtonsPanel::setRedraw() const
{
    _interface.setRedraw( REDRAW_BUTTONS );
}

void Interface::ButtonsPanel::SetPos( int32_t x, int32_t y )
{
    _isTouchLayout = Interface::isTouchLayout();

    if ( _isTouchLayout ) {
        // Eight buttons of 36 x 36 pixels in two columns, shown twice as big
        BorderWindow::SetPosition( x, y, 144, 288 );
    }
    else {
        // (The panel may have been the tall phone one before.)
        BorderWindow::SetPosition( x, y, 144, 72 );
        BorderWindow::SetPosition( x, y );
    }

    const int icnbtn = Settings::Get().isEvilInterfaceEnabled() ? ICN::ADVEBTNS : ICN::ADVBTNS;

    _buttonNextHero.setICNInfo( icnbtn, 0, 1 );
    _buttonHeroMovement.setICNInfo( icnbtn, 2, 3 );
    _buttonKingdom.setICNInfo( icnbtn, 4, 5 );
    _buttonSpell.setICNInfo( icnbtn, 6, 7 );
    _buttonEndTurn.setICNInfo( icnbtn, 8, 9 );
    _buttonAdventure.setICNInfo( icnbtn, 10, 11 );
    _buttonFile.setICNInfo( icnbtn, 12, 13 );
    _buttonSystem.setICNInfo( icnbtn, 14, 15 );

    _setButtonStatus();

    _applyLayout();
}

void Interface::ButtonsPanel::_applyLayout()
{
    _isSimultaneousLayout = isSimultaneousPlanning();

    if ( _isTouchLayout ) {
        // The buttons are drawn on a small picture (36 pixels per button), which is then drawn twice as big; the rectangles are those on the screen.
        const std::array<std::pair<fheroes2::Button *, fheroes2::Rect *>, 8> slots{ { { &_buttonEndTurn, &_endTurnRect },
                                                                                       { &_buttonNextHero, &_nextHeroRect },
                                                                                       { &_buttonHeroMovement, &_heroMovementRect },
                                                                                       { &_buttonFile, &_fileRect },
                                                                                       { &_buttonKingdom, &_kingdomRect },
                                                                                       { &_buttonSpell, &_spellRect },
                                                                                       { &_buttonAdventure, &_adventureRect },
                                                                                       { &_buttonSystem, &_systemRect } } };

        for ( size_t i = 0; i < slots.size(); ++i ) {
            const int32_t column = static_cast<int32_t>( i % 2 );
            const int32_t row = static_cast<int32_t>( i / 2 );

            slots[i].first->setPosition( column * 36, row * 36 );
            *slots[i].second = { GetArea().x + column * 72, GetArea().y + row * 72, 72, 72 };
        }

        return;
    }

    int32_t x = GetArea().x;
    int32_t y = GetArea().y;

    if ( _isSimultaneousLayout ) {
        // Simultaneous turns: hero, town, undo, hold / spell, flag, computer, hourglass. The file options are part of the computer button.
        const int32_t w = _buttonNextHero.area().width;
        const int32_t h = _buttonNextHero.area().height;

        _buttonNextHero.setPosition( x, y );
        _buttonKingdom.setPosition( x + w, y );
        _buttonHeroMovement.setPosition( x + w * 2, y );
        _buttonFile.setPosition( x + w * 3, y );

        _buttonSpell.setPosition( x, y + h );
        _buttonAdventure.setPosition( x + w, y + h );
        _buttonSystem.setPosition( x + w * 2, y + h );
        _buttonEndTurn.setPosition( x + w * 3, y + h );

        _nextHeroRect = _buttonNextHero.area();
        _kingdomRect = _buttonKingdom.area();
        _heroMovementRect = _buttonHeroMovement.area();
        _fileRect = _buttonFile.area();
        _spellRect = _buttonSpell.area();
        _adventureRect = _buttonAdventure.area();
        _systemRect = _buttonSystem.area();
        _endTurnRect = _buttonEndTurn.area();

        return;
    }

    // Top row
    _buttonNextHero.setPosition( x, y );
    _nextHeroRect = _buttonNextHero.area();

    _buttonHeroMovement.setPosition( _nextHeroRect.x + _nextHeroRect.width, y );
    _heroMovementRect = _buttonHeroMovement.area();

    _buttonKingdom.setPosition( _heroMovementRect.x + _heroMovementRect.width, y );
    _kingdomRect = _buttonKingdom.area();

    _buttonSpell.setPosition( _kingdomRect.x + _kingdomRect.width, y );
    _spellRect = _buttonSpell.area();

    // Bottom row
    y = _nextHeroRect.y + _nextHeroRect.height;

    _buttonEndTurn.setPosition( x, y );
    _endTurnRect = _buttonEndTurn.area();

    _buttonAdventure.setPosition( _endTurnRect.x + _endTurnRect.width, y );
    _adventureRect = _buttonAdventure.area();

    _buttonFile.setPosition( _adventureRect.x + _adventureRect.width, y );
    _fileRect = _buttonFile.area();

    _buttonSystem.setPosition( _fileRect.x + _fileRect.width, y );
    _systemRect = _buttonSystem.area();
}

void Interface::ButtonsPanel::_redraw()
{
    const Settings & conf = Settings::Get();

    if ( conf.isHideInterfaceEnabled() ) {
        if ( !conf.ShowButtons() ) {
            return;
        }

        BorderWindow::Redraw();
    }

    // The option may have been switched since the buttons were placed
    if ( _isSimultaneousLayout != isSimultaneousPlanning() ) {
        _applyLayout();
    }

    _setButtonStatus();

    if ( _isTouchLayout ) {
        _redrawTouch();
        return;
    }

    _buttonNextHero.draw();
    _buttonHeroMovement.draw();

    if ( isSimultaneousPlanning() ) {
        // Simultaneous turns: this button always shows the undo icon. It removes the last stop of the route.
        const bool isEvilInterface = conf.isEvilInterfaceEnabled();
        const bool isPressed = _buttonHeroMovement.isEnabled() && _buttonHeroMovement.isPressed();
        const fheroes2::Sprite undoButton
            = makeUndoButton( Assets::getImage( isEvilInterface ? ICN::ADVEBTNS : ICN::ADVBTNS, isPressed ? 3 : 2 ), isPressed ? 1 : 0, isEvilInterface );

        fheroes2::Blit( undoButton, fheroes2::Display::instance(), _heroMovementRect.x, _heroMovementRect.y );
    }

    _buttonKingdom.draw();
    _buttonSpell.draw();
    _buttonEndTurn.draw();
    _buttonAdventure.draw();
    _buttonFile.draw();

    if ( isSimultaneousPlanning() ) {
        // Simultaneous turns: the file button is the hold button.
        const bool isEvilInterface = conf.isEvilInterfaceEnabled();
        const bool isPressed = _buttonFile.isEnabled() && _buttonFile.isPressed();
        const fheroes2::Sprite holdButton = makeHoldButton( Assets::getImage( isEvilInterface ? ICN::ADVEBTNS : ICN::ADVBTNS, isPressed ? 13 : 12 ), isPressed ? 1 : 0, isEvilInterface );

        fheroes2::Blit( holdButton, fheroes2::Display::instance(), _fileRect.x, _fileRect.y );
    }

    _buttonSystem.draw();
}

void Interface::ButtonsPanel::_redrawTouch()
{
    const Settings & conf = Settings::Get();
    const bool isEvilInterface = conf.isEvilInterfaceEnabled();

    fheroes2::Image small( 72, 144 );
    small.reset();

    _buttonNextHero.draw( small );
    _buttonHeroMovement.draw( small );

    if ( isSimultaneousPlanning() ) {
        const bool isPressed = _buttonHeroMovement.isEnabled() && _buttonHeroMovement.isPressed();
        const fheroes2::Sprite undoButton
            = makeUndoButton( Assets::getImage( isEvilInterface ? ICN::ADVEBTNS : ICN::ADVBTNS, isPressed ? 3 : 2 ), isPressed ? 1 : 0, isEvilInterface );

        fheroes2::Blit( undoButton, small, 0, 36 );
    }

    _buttonKingdom.draw( small );
    _buttonSpell.draw( small );
    _buttonEndTurn.draw( small );
    _buttonAdventure.draw( small );
    _buttonFile.draw( small );

    if ( isSimultaneousPlanning() ) {
        const bool isPressed = _buttonFile.isEnabled() && _buttonFile.isPressed();
        const fheroes2::Sprite holdButton = makeHoldButton( Assets::getImage( isEvilInterface ? ICN::ADVEBTNS : ICN::ADVBTNS, isPressed ? 13 : 12 ), isPressed ? 1 : 0, isEvilInterface );

        fheroes2::Blit( holdButton, small, 36, 36 );
    }

    _buttonSystem.draw( small );

    fheroes2::Image big( 144, 288 );
    fheroes2::Resize( small, big );

    fheroes2::Blit( big, fheroes2::Display::instance(), GetArea().x, GetArea().y );
}

fheroes2::GameMode Interface::ButtonsPanel::queueEventProcessing()
{
    captureMouse();

    LocalEvent & le = LocalEvent::Get();

    // In the "no interface" mode, the buttons panel may be overlapped by other UI elements, so we can't render the
    // pressed or released buttons exclusively in a usual way. The overlapping UI elements should also be rendered.
    const auto drawOnPressOrRelease = [this, &le]( fheroes2::Button & button, const fheroes2::Rect & buttonRect ) {
        bool shouldRedraw = false;

        if ( le.isMouseLeftButtonPressedInArea( buttonRect ) ) {
            if ( !button.isPressed() && button.press() ) {
                shouldRedraw = true;
            }
        }
        else {
            if ( !button.isReleased() && button.release() ) {
                shouldRedraw = true;
            }
        }

        if ( shouldRedraw ) {
            _interface.redraw( REDRAW_BUTTONS );

            // Render now only the changed part of the screen.
            fheroes2::Display::instance().render( buttonRect );
        }
    };

    drawOnPressOrRelease( _buttonNextHero, _nextHeroRect );
    drawOnPressOrRelease( _buttonHeroMovement, _heroMovementRect );
    drawOnPressOrRelease( _buttonKingdom, _kingdomRect );
    drawOnPressOrRelease( _buttonSpell, _spellRect );
    drawOnPressOrRelease( _buttonEndTurn, _endTurnRect );
    drawOnPressOrRelease( _buttonAdventure, _adventureRect );
    drawOnPressOrRelease( _buttonFile, _fileRect );
    drawOnPressOrRelease( _buttonSystem, _systemRect );

    fheroes2::GameMode res = fheroes2::GameMode::CANCEL;

    // Move the window border.
    if ( Settings::Get().ShowButtons() && BorderWindow::QueueEventProcessing() ) {
        setRedraw();
    }
    else if ( _buttonNextHero.isEnabled() && le.MouseClickLeft( _nextHeroRect ) ) {
        _interface.EventNextHero();
    }
    else if ( _buttonHeroMovement.isEnabled() && le.MouseClickLeft( _heroMovementRect ) ) {
        res = _interface.EventHeroMovement();
    }
    // The 'MouseLongPressLeft()' for '_heroMovementRect' should be called only if current hero
    // has valid path not to trigger the '_mouseButtonLongPressDelay'.
    // The inlined 'isMouseLeftButtonPressedInArea()' method is called not to call 'isValidForMovement()'
    // method every time this button is enabled.
    else if ( _buttonHeroMovement.isEnabled() && le.isMouseLeftButtonPressedInArea( _heroMovementRect ) &&
              []() {
                  const Heroes * currentHero = GetFocusHeroes();
                  assert( currentHero != nullptr );

                  return currentHero->GetPath().isValidForMovement();
              }()
              && le.MouseLongPressLeft( _heroMovementRect ) ) {
        _interface.EventResetHeroPath();
    }
    else if ( le.MouseClickLeft( _kingdomRect ) ) {
        _interface.EventKingdomInfo();
    }
    else if ( _buttonSpell.isEnabled() && le.MouseClickLeft( _spellRect ) ) {
        _interface.EventCastSpell();
    }
    else if ( le.MouseClickLeft( _endTurnRect ) ) {
        res = _interface.EventEndTurn();
    }
    else if ( le.MouseClickLeft( _adventureRect ) ) {
        res = _interface.EventAdventureDialog();
    }
    else if ( le.MouseClickLeft( _fileRect ) ) {
        if ( isSimultaneousPlanning() ) {
            if ( _buttonFile.isEnabled() ) {
                _interface.EventHoldHero();
            }
        }
        else {
            res = _interface.EventFileDialog();
        }
    }
    else if ( le.MouseClickLeft( _systemRect ) ) {
        if ( isSimultaneousPlanning() ) {
            res = _interface.EventComputerDialog();
        }
        else {
            _interface.EventSystemDialog();
        }
    }
    else if ( le.isMouseRightButtonPressedInArea( _nextHeroRect ) ) {
        fheroes2::showStandardTextMessage( _( "Next Hero" ), _( "Select the next Hero." ), Dialog::ZERO );
    }
    else if ( le.isMouseRightButtonPressedInArea( _heroMovementRect ) && isSimultaneousPlanning() ) {
        fheroes2::showStandardTextMessage( _( "Undo Last Stop" ), _( "Remove the last stop of the hero's route. Press and hold this button to remove the whole route." ), Dialog::ZERO );
    }
    else if ( le.isMouseRightButtonPressedInArea( _heroMovementRect ) ) {
        fheroes2::showStandardTextMessage(
            _( "Hero Movement" ),
            _( "Start the Hero's movement along the current path or re-visit the object occupied by the Hero. Press and hold this button to reset the Hero's path." ),
            Dialog::ZERO );
    }
    else if ( le.isMouseRightButtonPressedInArea( _kingdomRect ) ) {
        fheroes2::showStandardTextMessage( _( "Kingdom Summary" ), _( "View a summary of your Kingdom." ), Dialog::ZERO );
    }
    else if ( le.isMouseRightButtonPressedInArea( _spellRect ) ) {
        fheroes2::showStandardTextMessage( _( "Cast Spell" ), _( "Cast an adventure spell." ), Dialog::ZERO );
    }
    else if ( le.isMouseRightButtonPressedInArea( _endTurnRect ) ) {
        fheroes2::showStandardTextMessage( _( "End Turn" ), _( "End your turn and let the computer take its turn." ), Dialog::ZERO );
    }
    else if ( le.isMouseRightButtonPressedInArea( _adventureRect ) ) {
        fheroes2::showStandardTextMessage( _( "Adventure Options" ), _( "Bring up the adventure options menu." ), Dialog::ZERO );
    }
    else if ( le.isMouseRightButtonPressedInArea( _fileRect ) && isSimultaneousPlanning() ) {
        fheroes2::showStandardTextMessage( _( "Hold" ),
                                           _( "Make the hero wait one step where his plotted route ends, before he moves on. Click it several times to wait longer. Undo removes the last wait." ),
                                           Dialog::ZERO );
    }
    else if ( le.isMouseRightButtonPressedInArea( _systemRect ) && isSimultaneousPlanning() ) {
        fheroes2::showStandardTextMessage( _( "Computer" ), _( "Save, load or quit the game, or change the settings of the game." ), Dialog::ZERO );
    }
    else if ( le.isMouseRightButtonPressedInArea( _fileRect ) ) {
        fheroes2::showStandardTextMessage( _( "File Options" ), _( "Bring up the file options menu, allowing you to load, save, start a new game or quit." ),
                                           Dialog::ZERO );
    }
    else if ( le.isMouseRightButtonPressedInArea( _systemRect ) ) {
        fheroes2::showStandardTextMessage( _( "System Options" ), _( "Bring up the system options menu, allowing you to customize your game." ), Dialog::ZERO );
    }

    return res;
}

void Interface::ButtonsPanel::_setButtonStatus()
{
    Heroes * currentHero = GetFocusHeroes();

    if ( !isSimultaneousPlanning() ) {
        // The file button is always available (in simultaneous turns it is the hold button)
        _buttonFile.enable();
    }

    if ( isSimultaneousPlanning() ) {
        // Undo button: active only while the hero has a plotted route.
        _buttonHeroMovement.setICNIndexes( 2, 3 );

        if ( currentHero && ( currentHero->GetPath().isValidForMovement() || currentHero->hasHolds() ) ) {
            _buttonHeroMovement.enable();
        }
        else {
            _buttonHeroMovement.disable();
        }

        // Hold button: needs a selected hero
        if ( currentHero ) {
            _buttonFile.enable();
        }
        else {
            _buttonFile.disable();
        }
    }
    else if ( currentHero && currentHero->GetPath().isValidForMovement() && currentHero->MayStillMove( false, true ) ) {
        // Move button: to move the hero by the specified path.
        _buttonHeroMovement.setICNIndexes( 2, 3 );
        _buttonHeroMovement.enable();
    }
    else if ( currentHero && MP2::isRevisitAllowedForObject( currentHero->getObjectTypeUnderHero(), currentHero->isShipMaster() ) ) {
        // Action button: to visit the action object hero is standing on.
        _buttonHeroMovement.setICNIndexes( 16, 17 );
        _buttonHeroMovement.enable();
    }
    else if ( currentHero && currentHero->GetPath().isValidForMovement() ) {
        // Inactive button: to show the hero's path can be reset.
        _buttonHeroMovement.setICNIndexes( 18, 19 );
        _buttonHeroMovement.enable();
    }
    else {
        // Inactive button (disabled): to show that the hero as no path specified.
        _buttonHeroMovement.setICNIndexes( 18, 19 );
        _buttonHeroMovement.disable();
    }

    if ( currentHero && currentHero->HaveSpellBook() && currentHero->MayCastAdventureSpells() ) {
        _buttonSpell.enable();
    }
    else {
        _buttonSpell.disable();
    }

    const Kingdom & kingdom = world.GetKingdom( Settings::Get().CurrentColor() );
    const VecHeroes & heroes = kingdom.GetHeroes();

    const bool isMovableHeroPresent = std::any_of( heroes.begin(), heroes.end(), []( const Heroes * hero ) {
        assert( hero != nullptr );

        return hero->MayStillMove( false, false );
    } );

    if ( isMovableHeroPresent ) {
        _buttonNextHero.enable();
    }
    else {
        _buttonNextHero.disable();
    }
}
