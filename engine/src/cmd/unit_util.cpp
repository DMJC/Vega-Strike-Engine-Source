/*
 * unit_util.cpp
 *
 * Vega Strike - Space Simulation, Combat and Trading
 * Copyright (C) 2001-2026 The Vega Strike Contributors:
 * Project creator: Daniel Horn
 * Original development team: As listed in the AUTHORS file
 * Current development team: Roy Falk, Benjamen R. Meyer, Stephen G. Tuggy
 *
 * https://github.com/vegastrike/Vega-Strike-Engine-Source
 *
 * This file is part of Vega Strike.
 *
 * Vega Strike is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * Vega Strike is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Vega Strike.  If not, see <https://www.gnu.org/licenses/>.
 */


#include <string>
#include "cmd/unit_generic.h"
#include "gfx/cockpit.h"
#include "cmd/planet.h"
#include "gfx/animation.h"
#include "src/config_xml.h"
#include "cmd/unit_util.h"
#include "src/config_xml.h"
#include "root_generic/vs_globals.h"
#include "cmd/pilot.h"
#include "src/universe_util.h"
#include <map>
#include <vector>
#include "src/universe.h"

using std::string;
namespace UnitUtil {

void switchFg(Unit *my_unit, string arg) {
    if (!my_unit) {
        return;
    }
    string type = my_unit->name;
    int nr_waves_left = 0;
    int nr_ships = 1;
    string order("default");
    Flightgroup *fg = my_unit->getFlightgroup();
    if (fg) {
        type = fg->type;
        nr_waves_left = fg->nr_waves_left;
        nr_ships = 1;
        fg->Decrement(my_unit);
        order = fg->ainame;
    }
    fg = Flightgroup::newFlightgroup(arg, type, FactionUtil::GetFaction(
            my_unit->faction), order, nr_ships, nr_waves_left, "", "", mission);
    my_unit->SetFg(fg, fg->nr_ships_left - 1);
}

int communicateTo(Unit *my_unit, Unit *other_unit, float mood) {
    if (!my_unit) {
        return 0;
    }
    unsigned char sex = 0;
    Cockpit *tmp;
    if ((tmp = _Universe->isPlayerStarship(my_unit))) {
        if (other_unit) {
            Animation *ani = other_unit->pilot->getCommFace(other_unit, mood, sex);
            if (NULL != ani) {
                tmp->SetCommAnimation(ani, other_unit, mood);
            }
        }
    }
    return sex;
}

static Animation *CommAnimationNamed(const string &anim) {
    static Hashtable<std::string, Animation, 63> AniHashTable;
    Animation *vid = AniHashTable.Get(anim);
    if (NULL == vid) {
        vid = new Animation(anim.c_str());
        AniHashTable.Put(anim, vid);
    }
    return vid;
}

bool commSpeak(Unit *my_unit, string face, string sound, string mood) {
    Cockpit *cockpit = my_unit ? _Universe->isPlayerStarship(my_unit) : nullptr;
    if (!cockpit) {
        return false;
    }
    cockpit->SetCommAnimation(CommAnimationNamed(face), NULL);
    if (!mood.empty()) {
        cockpit->CommMood(mood);
    }
    if (!sound.empty()) {
        UniverseUtil::playSoundCockpit(sound);
        cockpit->CommSpeak(NULL, sound);
    }
    return true;
}

bool commVoice(Unit *my_unit, string sound) {
    Cockpit *cockpit = my_unit ? _Universe->isPlayerStarship(my_unit) : nullptr;
    return cockpit && cockpit->CommSpeak(NULL, sound);
}

void setCommFace(Unit *my_unit, string face, int sex) {
    if (!my_unit) {
        return;
    }
    // Kept: pilots hold on to them
    static auto &faces = *new std::map<std::string, std::vector<Animation *>>;
    std::vector<Animation *> &moods = faces[face];
    if (moods.empty()) {
        moods.push_back(CommAnimationNamed(face));
    }
    my_unit->pilot->SetCommFace(&moods, static_cast<unsigned char>(sex));
}

bool commAnimation(Unit *my_unit, string anim) {
    if (!my_unit) {
        return false;
    }
    Cockpit *tmp;
    if ((tmp = _Universe->isPlayerStarship(my_unit))) {
        tmp->SetCommAnimation(CommAnimationNamed(anim), NULL);
        return true;
    } else {
        return false;
    }
}
}

