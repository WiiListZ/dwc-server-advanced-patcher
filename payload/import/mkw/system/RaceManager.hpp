#pragma once

#if RMC

#  include "Timer.hpp"

namespace wwfc::mkw
{

// The rules of the current mode (VS race, battle, ...). The game was built with
// CodeWarrior, whose vtables start with two empty words.
struct RaceMode {
    struct VTable {
        FILL(0x00, 0x08);
        /* 0x08 */ bool (*canRaceEnd)(RaceMode* self);
        // Finishes every local player that is still racing.
        /* 0x0C */ void (*endLocalPlayers)(RaceMode* self);
        /* 0x10 */ void (*update)(RaceMode* self);
        FILL(0x14, 0x40);
    };

    static_assert(sizeof(VTable) == 0x40);

    /* 0x00 */ const VTable* m_vtable;
};

class RaceManager
{
public:
    static RaceManager* Instance()
    {
        extern RaceManager* s_instance AT(
            RMCXD_PORT(0x809BD730, 0x809B8F70, 0x809BC790, 0x809ABD70, 0x809BDFB0)
        );
        return s_instance;
    }

    class Player
    {
    public:
        FILL(0x00, 0x08);
        /* 0x08 */ u8 m_id;
        FILL(0x09, 0x40);
        /* 0x40 */ Time* m_raceFinishTime;
    };

    enum class EState {
        INTRO                = 0,
        COUNTDOWN            = 1,
        RACE                 = 2,
        FINISHED             = 3,
        FINISHED_TIME_ATTACK = 4,
    };

    FILL(0x00, 0x10);

    /* 0x10 */ RaceMode* m_mode;
    /* 0x14 */ Timer*    m_timer;

    FILL(0x18, 0x28);

    /* 0x28 */ EState m_state;
};

} // namespace wwfc::mkw

#endif // RMC
