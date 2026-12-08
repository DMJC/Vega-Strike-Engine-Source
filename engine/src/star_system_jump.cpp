/*
 * star_system_jump.cpp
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

#include "src/vegastrike.h"
#include "src/star_system.h"
#include "cmd/planet.h"
#include "root_generic/lin_time.h"
#include "src/hashtable.h"
#include "gfx/animation.h"
#include "root_generic/vs_globals.h"
#include "src/config_xml.h"
#include "cmd/container.h"
#include "root_generic/xml_support.h"
#include <assert.h>
#include "gfx/cockpit.h"
#include "src/audiolib.h"
#include "cmd/images.h"
#include "cmd/script/flightgroup.h"
#include <algorithm>
#include <string>
#include <vector>

#include "gfx/jump_vortex.h"
#include "root_generic/options.h"

void CacheJumpStar(bool destroy) {
    static Animation* cached_ani = nullptr;
    static bool initialized = false;
    if (!initialized) {
        initialized = true;
        // The procedural vortex has no animation to load in advance
        if (!JumpVortex::IsVortexName(configuration().graphics.jump_gate)) {
            cached_ani = new Animation(configuration().graphics.jump_gate.c_str(), true, 0.1, MIPMAP, false);
        }
    }
    if (destroy) {
        delete cached_ani;
        cached_ani = nullptr;
    }
}

extern std::vector<unorigdest *> pendingjump;
static std::vector<unsigned int> AnimationNulls;

/// A jump effect: a sprite animation or, when the data set names "vortex", a procedural vortex
class ResizeAni {
public:
    Animation *a;
    JumpVortex *v;
    float percent;

    ResizeAni(Animation *ani, JumpVortex *vortex, float percent) : a(ani), v(vortex), percent(percent) {
    }

    bool Empty() const {
        return a == nullptr && v == nullptr;
    }
    void SetPosition(const QVector &pos) {
        if (a) {
            a->SetPosition(pos);
        }
        if (v) {
            v->SetPosition(pos);
        }
    }
    void SetOrientation(const Vector &p, const Vector &q, const Vector &r) {
        if (a) {
            a->SetOrientation(p, q, r);
        }
        if (v) {
            v->SetOrientation(p, q, r);
        }
    }
    void SetDimensions(float width, float height) {
        if (a) {
            a->SetDimensions(width, height);
        }
        if (v) {
            v->SetDimensions(width, height);
        }
    }
    void GetDimensions(float &width, float &height) const {
        width = height = 0;
        if (a) {
            a->GetDimensions(width, height);
        }
        if (v) {
            v->GetDimensions(width, height);
        }
    }
    bool Done() const {
        return a ? a->Done() : (v == nullptr || v->Done());
    }
    void Delete() {
        delete a;
        delete v;
        a = nullptr;
        v = nullptr;
    }
};
static std::vector<ResizeAni> JumpAnimations;
static std::vector<ResizeAni> VolatileJumpAnimations;

Animation *GetVolatileAni(unsigned int which) {
    if (which < VolatileJumpAnimations.size()) {
        return VolatileJumpAnimations[which].a;
    }
    return NULL;
}

unsigned int AddAnimation(const QVector &pos,
        const float size,
        bool mvolatile,
        const std::string &name,
        float percentgrow) {
    std::vector<ResizeAni> *ja = mvolatile ? &VolatileJumpAnimations : &JumpAnimations;

    ResizeAni effect(nullptr, nullptr, percentgrow);
    if (JumpVortex::IsVortexName(name)) {
        effect.v = new JumpVortex();
        if (mvolatile) {
            // Nothing will tell a volatile effect when to go: it fades from the start
            effect.v->BeginFading();
        }
    } else {
        effect.a = new Animation(name.c_str(), true, .1, MIPMAP, false);
    }
    unsigned int i;
    if (mvolatile || AnimationNulls.empty()) {
        i = ja->size();
        ja->push_back(effect);
    } else {
        assert(JumpAnimations[AnimationNulls.back()].Empty());
        JumpAnimations[AnimationNulls.back()] = effect;
        i = AnimationNulls.back();
        AnimationNulls.pop_back();
    }
    (*ja)[i].SetDimensions(size, size);
    (*ja)[i].SetPosition(pos);
    if ((*ja)[i].v) {
        (*ja)[i].v->SetFullSize(size);
    }
    return i;
}

static unsigned int AddJumpAnimation(const QVector &pos, const float size, bool mvolatile = false) {
    return AddAnimation(pos, size, mvolatile, configuration().graphics.jump_gate, .95);
}

void StarSystem::VolitalizeJumpAnimation(const int ani) {
    if (ani != -1) {
        ResizeAni effect = JumpAnimations[ani];
        effect.percent = configuration().graphics.jump_animation_shrink_flt;
        if (effect.v) {
            effect.v->BeginFading();
        }
        VolatileJumpAnimations.push_back(effect);
        JumpAnimations[ani].a = nullptr;
        JumpAnimations[ani].v = nullptr;
        AnimationNulls.push_back(ani);
    }
}

void StarSystem::DrawJumpStars() {
    for (const auto& jump : pendingjump) {
        const int k = jump->animation;
        if (k != -1) {
            const Unit* un = jump->un.GetUnit();
            if (un) {
                Vector p, q, r;
                un->GetOrientation(p, q, r);

                JumpAnimations[k].SetPosition(
                                     un->Position() + r.Cast() * un->rSize() * (jump->delay + .25));
                JumpAnimations[k].SetOrientation(p, q, r);
                const float full = un->rSize() * configuration().graphics.jump_gate_size_dbl;
                const double total = un->jump_drive.Delay();
                const double elapsed = total - jump->delay;
                float dd = full * elapsed / total;
                if (JumpAnimations[k].v) {
                    // The vortex's cone grows from when it appears (after its energy cloud) until the jump
                    const double lead = JumpVortex::ConeDelay();
                    dd = full * static_cast<float>(std::min(std::max((elapsed - lead) / std::max(total - lead, 0.1), 0.0), 1.0));
                    JumpAnimations[k].v->SetFullSize(full);
                }
                JumpAnimations[k].SetDimensions(dd, dd);
            }
        }
    }
    std::vector<const JumpVortex *> vortices;
    for (const auto& jump_animation : JumpAnimations) {
        if (jump_animation.a) {
            jump_animation.a->Draw();
        }
        if (jump_animation.v) {
            vortices.push_back(jump_animation.v);
        }
    }
    for (auto& jump_animation : VolatileJumpAnimations) {
        if (!jump_animation.Empty()) {
            float width;
            float height;
            jump_animation.GetDimensions(width, height);
            // A vortex's cone keeps its size until it has appeared
            if (!jump_animation.v || jump_animation.v->ConeShowing()) {
                jump_animation.SetDimensions(jump_animation.percent * width, jump_animation.percent * height);
            }
            if (!jump_animation.Done()) {
                if (jump_animation.a) {
                    jump_animation.a->Draw();
                }
                if (jump_animation.v) {
                    vortices.push_back(jump_animation.v);
                }
            }
        }
    }
    JumpVortex::DrawAll(vortices);
    const auto first_to_remove = std::stable_partition(VolatileJumpAnimations.begin(), VolatileJumpAnimations.end(),
                                                 [](ResizeAni& ani) -> bool {
                                                     return !ani.Done();
                                                 });
    for (auto iter = first_to_remove; iter != VolatileJumpAnimations.end(); ++iter) {
        iter->Delete();
    }
    VolatileJumpAnimations.erase(first_to_remove, VolatileJumpAnimations.end());
}

void StarSystem::DoJumpingComeSightAndSound(Unit *un) {
    Vector p, q, r;
    un->GetOrientation(p, q, r);
    unsigned int myani = AddJumpAnimation(un->LocalPosition(), un->rSize() * configuration().graphics.jump_gate_size_flt, true);
    VolatileJumpAnimations[myani].SetOrientation(p, q, r);
}

int StarSystem::DoJumpingLeaveSightAndSound(Unit *un) {
    int ani;
    Vector p, q, r;
    un->GetOrientation(p, q, r);
    ani = AddJumpAnimation(un->Position() + r.Cast() * un->rSize() * (un->jump_drive.Delay() + .25),
            10 * un->rSize());
    static boost::optional<int> jump_leave{};
    if (jump_leave == boost::none) {
        jump_leave = AUDCreateSound(configuration().audio.unit_audio.jump_leave, false);
    }
    AUDPlay(jump_leave.get(), un->LocalPosition(), un->GetVelocity(), 1);
    return ani;
}

