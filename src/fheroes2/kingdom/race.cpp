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
#include "race.h"

#include <algorithm>
#include <cassert>

#include "rand.h"
#include "translations.h"

namespace
{
    bool isExpansionOn = false;

    struct ExpansionRaceInfo
    {
        int race;
        const char * name;
        const char * doubleLinedName;
        bool isMagical;
        bool isEvil;
    };

    const ExpansionRaceInfo expansionRaces[] = { { Race::SEAE, "Sea Elves", "Sea\nElves", true, false },
                                                 { Race::DWUH, "Dwarven Underhive", "Dwarven\nUnderhive", false, false },
                                                 { Race::FREE, "Free Peoples", "Free\nPeoples", false, false },
                                                 { Race::RUNA, "The Runa", "The\nRuna", true, false },
                                                 { Race::SWMP, "Swamp Masters", "Swamp\nMasters", false, true } };

    const ExpansionRaceInfo * findExpansionRace( const int race )
    {
        for ( const ExpansionRaceInfo & info : expansionRaces ) {
            if ( info.race == race ) {
                return &info;
            }
        }

        return nullptr;
    }
}

bool Race::isExpansionRace( const int race )
{
    return findExpansionRace( race ) != nullptr;
}

bool Race::isExpansionEnabled()
{
    return isExpansionOn;
}

void Race::setExpansionEnabled( const bool isEnabled )
{
    isExpansionOn = isEnabled;
}

const std::vector<int> & Race::selectableRaces()
{
    static const std::vector<int> originalOnly{ Race::KNGT, Race::BARB, Race::SORC, Race::WRLK, Race::WZRD, Race::NECR };
    static const std::vector<int> withExpansion{ Race::KNGT, Race::BARB, Race::SORC, Race::WRLK, Race::WZRD, Race::NECR,
                                                 Race::SEAE, Race::DWUH, Race::FREE, Race::RUNA, Race::SWMP };

    return isExpansionOn ? withExpansion : originalOnly;
}

uint8_t Race::toIndex( const int race )
{
    if ( race <= 0 || ( race & ( race - 1 ) ) != 0 ) {
        // None, or not a single race (a mask of several)
        return 255;
    }

    uint8_t index = 0;
    for ( int bits = race; ( bits & 1 ) == 0; bits >>= 1 ) {
        ++index;
    }

    return index;
}

int Race::fromIndex( const int index )
{
    if ( index < 0 || index >= 31 ) {
        return Race::NONE;
    }

    return 1 << index;
}

const char * Race::String( int race )
{
    if ( const ExpansionRaceInfo * info = findExpansionRace( race ) ) {
        return _( info->name );
    }

    switch ( race ) {
    case Race::KNGT:
        return _( "Knight" );
    case Race::BARB:
        return _( "Barbarian" );
    case Race::SORC:
        return _( "Sorceress" );
    case Race::WRLK:
        return _( "Warlock" );
    case Race::WZRD:
        return _( "Wizard" );
    case Race::NECR:
        return _( "Necromancer" );
    case Race::MULT:
        return _( "Multi" );
    case Race::RAND:
        return _( "race|Random" );
    case Race::NONE:
        return _( "race|Neutral" );
    default:
        // Did you add a new race? Add the logic above!
        assert( 0 );
        break;
    }

    return _( "race|Neutral" );
}

const char * Race::DoubleLinedString( int race )
{
    if ( const ExpansionRaceInfo * info = findExpansionRace( race ) ) {
        return _( info->doubleLinedName );
    }

    switch ( race ) {
    case Race::KNGT:
        return _( "doubleLined|Knight" );
    case Race::BARB:
        return _( "doubleLined|Barbarian" );
    case Race::SORC:
        return _( "doubleLined|Sorceress" );
    case Race::WRLK:
        return _( "doubleLined|Warlock" );
    case Race::WZRD:
        return _( "doubleLined|Wizard" );
    case Race::NECR:
        return _( "doubleLined|Necro-\nmancer" );
    case Race::MULT:
        return _( "doubleLinedRace|Multi" );
    case Race::RAND:
        return _( "doubleLinedRace|Random" );
    case Race::NONE:
        return _( "doubleLinedRace|Neutral" );
    default:
        // Did you add a new race? Add the logic above!
        assert( 0 );
        break;
    }

    return _( "doubleLinedRace|Neutral" );
}

int Race::Rand()
{
    const std::vector<int> & races = selectableRaces();

    return races[Rand::Get( 0, static_cast<uint32_t>( races.size() - 1 ) )];
}

bool Race::isMagicalRace( const int race )
{
    if ( const ExpansionRaceInfo * info = findExpansionRace( race ) ) {
        return info->isMagical;
    }

    switch ( race ) {
    case KNGT:
    case BARB:
        return false;
    case SORC:
    case WRLK:
    case WZRD:
    case NECR:
        return true;
    default:
        assert( 0 );
        break;
    }

    return false;
}

bool Race::isEvilRace( const int race )
{
    if ( const ExpansionRaceInfo * info = findExpansionRace( race ) ) {
        return info->isEvil;
    }

    switch ( race ) {
    case BARB:
    case WRLK:
    case NECR:
        return true;
    case KNGT:
    case SORC:
    case WZRD:
    case MULT:
    case RAND:
        return false;
    default:
        assert( 0 );
        break;
    }

    return false;
}

int Race::IndexToRace( const int index )
{
    // The indexes 0 to 7 are those of the map files; the others are the expansion races (never in the original map files).
    if ( index < 0 || index > 30 ) {
        return Race::NONE;
    }

    const int race = 1 << index;

    if ( race <= Race::RAND || ( isExpansionOn && isExpansionRace( race ) ) ) {
        return race;
    }

    return Race::NONE;
}

uint32_t Race::getRaceIcnIndex( const int race, const bool isActivePlayer )
{
    if ( isExpansionRace( race ) ) {
        // Placeholder until the races have their own icons
        return isActivePlayer ? 57 : 76;
    }

    switch ( race ) {
    case Race::KNGT:
        return isActivePlayer ? 51 : 70;
    case Race::BARB:
        return isActivePlayer ? 52 : 71;
    case Race::SORC:
        return isActivePlayer ? 53 : 72;
    case Race::WRLK:
        return isActivePlayer ? 54 : 73;
    case Race::WZRD:
        return isActivePlayer ? 55 : 74;
    case Race::NECR:
        return isActivePlayer ? 56 : 75;
    case Race::MULT:
        return isActivePlayer ? 57 : 76;
    case Race::RAND:
        return 58;
    default:
        // Did you add a new race? Add the logic above!
        assert( 0 );
        break;
    }

    return 58;
}

int Race::getNextRace( const int race )
{
    // The order of the choice screens: the selectable races, then "random", then again the first one.
    const std::vector<int> & races = selectableRaces();

    if ( race == Race::RAND ) {
        return races.front();
    }

    const auto iter = std::find( races.begin(), races.end(), race );
    if ( iter == races.end() ) {
        // An expansion race while the expansion is off (for example from another player): start again from the first one.
        assert( isExpansionRace( race ) );
        return races.front();
    }

    return iter + 1 == races.end() ? static_cast<int>( Race::RAND ) : *( iter + 1 );
}

int Race::getPreviousRace( const int race )
{
    const std::vector<int> & races = selectableRaces();

    if ( race == Race::RAND ) {
        return races.back();
    }

    const auto iter = std::find( races.begin(), races.end(), race );
    if ( iter == races.end() ) {
        assert( isExpansionRace( race ) );
        return races.back();
    }

    return iter == races.begin() ? static_cast<int>( Race::RAND ) : *( iter - 1 );
}
