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

#pragma once

#include <cstdint>
#include <vector>

namespace Race
{
    enum
    {
        NONE = 0x00,
        KNGT = 0x01,
        BARB = 0x02,
        SORC = 0x04,
        WRLK = 0x08,
        WZRD = 0x10,
        NECR = 0x20,
        MULT = 0x40,
        RAND = 0x80,
        ALL = KNGT | BARB | SORC | WRLK | WZRD | NECR,

        // Frozen in Time races. They are added next to the six original ones and never replace them. The values are single bits above the
        // original ones, so there is room for 24 races in all. The race is a 32-bit number in the saved game (castles, heroes, players), but still one byte
        // in the map files, the map editor format and the list of races in the header of a saved game (Maps::FileInfo): see the handout of R4.
        SEAE = 0x100, // Sea Elves
        DWUH = 0x200, // Dwarven Underhive
        FREE = 0x400, // Free Peoples
        RUNA = 0x800, // The Runa
        SWMP = 0x1000, // Swamp Masters
        EXPANSION = SEAE | DWUH | FREE | RUNA | SWMP
    };

    // The Frozen in Time races can be chosen only when the expansion rule set is on (off by default).
    bool isExpansionRace( const int race );
    bool isExpansionEnabled();
    void setExpansionEnabled( const bool isEnabled );

    // The races a player can choose from (and that "random" picks from), in the order of the choice screens. Without the expansion these are the six
    // original ones. The "random" entry itself is not in the list.
    const std::vector<int> & selectableRaces();

    // The race in one byte, for the network and the map files: the number of its bit (Knight 0, Barbarian 1 ... Random 7, Sea Elves 8 ...); 255 for none.
    uint8_t toIndex( const int race );
    int fromIndex( const int index );

    const char * String( int race );
    const char * DoubleLinedString( int race );
    int Rand();

    int IndexToRace( const int index );

    uint32_t getRaceIcnIndex( const int race, const bool isActivePlayer );

    int getNextRace( const int race );
    int getPreviousRace( const int race );

    bool isMagicalRace( const int race );
    bool isEvilRace( const int race );
}
