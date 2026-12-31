#if RMC

#  include "import/mkw/system/RaceConfig.hpp"
#  include "import/mkw/system/RaceManager.hpp"
#  include "import/mkw/system/System.hpp"
#  include "mkwRaceControl.hpp"
#  include "wwfcGPReport.hpp"
#  include "wwfcLibC.hpp"

namespace wwfc::mkw::RaceControl
{

namespace
{

// The command arrives on the network thread, but the race belongs to the main
// thread. Tick() therefore only points the race mode at a copy of its vtable
// whose update function is UpdateAndEndRace(). The game calls that on the main
// thread, at the point where it ends races itself.

enum class EPhase : u8 {
    // Nothing requested.
    IDLE,
    // Requested, waiting for the race to start.
    REQUESTED,
    // The next update of the race mode ends the race.
    ARMED,
    // The local players have finished, the others have not yet.
    DECIDED,
};

// About five seconds: the game updates the race mode every frame.
constexpr u16 ARMED_MAX_FRAMES = 300;

volatile EPhase s_phase        = EPhase::IDLE;
volatile bool   s_raceEnded    = false;
bool            s_waitReported = false;
u16             s_armedFrames  = 0;

const RaceMode::VTable* s_originalVTable = nullptr;
RaceMode::VTable        s_hookedVTable;

void Report(const char* result)
{
    GPReport::Report("wl:mkw_end_race", result);
}

void SetPhase(EPhase phase)
{
    s_phase       = phase;
    s_armedFrames = 0;
}

void UpdateAndEndRace(RaceMode* mode)
{
    mode->m_vtable = s_originalVTable;

    RaceManager* raceManager = RaceManager::Instance();
    if (s_phase == EPhase::ARMED && raceManager != nullptr && raceManager->m_mode == mode &&
        raceManager->m_state == RaceManager::EState::RACE) {
        // This is what the game calls when the outcome is decided. It shows
        // "Results have been determined. The race has ended." in the language of
        // the game, estimates the times and goes on to the results.
        mode->m_vtable->endLocalPlayers(mode);
        s_raceEnded = true;
    }

    mode->m_vtable->update(mode);
}

void Arm(RaceMode* mode)
{
    if (mode->m_vtable != &s_hookedVTable) {
        s_originalVTable = mode->m_vtable;
        std::memcpy(&s_hookedVTable, s_originalVTable, sizeof(s_hookedVTable));
        s_hookedVTable.update = UpdateAndEndRace;
    }

    s_raceEnded = false;
    SetPhase(EPhase::ARMED);
    // The main thread may run at any time from here on, so this comes last.
    asm volatile("" : : : "memory");
    mode->m_vtable = &s_hookedVTable;
}

bool IsInOnlineRace()
{
    if (!System::Instance().isCurrentSceneID(Scene::ESceneID::RACE)) {
        return false;
    }

    RaceConfig& config = RaceConfigManager::Instance()->getConfig();
    return config.isWifiVSRace() || config.isWifiBattle();
}

} // namespace

void RequestEndRace()
{
    // Asking again is harmless: players that have finished are left alone.
    s_waitReported = false;
    SetPhase(EPhase::REQUESTED);
}

void Tick()
{
    if (s_phase == EPhase::IDLE) {
        return;
    }

    if (!IsInOnlineRace()) {
        Report("not_in_race");
        SetPhase(EPhase::IDLE);
        return;
    }

    RaceManager* raceManager = RaceManager::Instance();
    if (raceManager == nullptr || raceManager->m_mode == nullptr) {
        return;
    }

    switch (raceManager->m_state) {
    case RaceManager::EState::INTRO:
    case RaceManager::EState::COUNTDOWN:
        if (!s_waitReported) {
            s_waitReported = true;
            Report("waiting_for_race");
        }
        return;

    case RaceManager::EState::RACE:
        break;

    case RaceManager::EState::FINISHED:
    case RaceManager::EState::FINISHED_TIME_ATTACK:
        Report("finished");
        SetPhase(EPhase::IDLE);
        return;
    }

    switch (s_phase) {
    case EPhase::REQUESTED:
        Arm(raceManager->m_mode);
        return;

    case EPhase::ARMED:
        if (s_raceEnded) {
            Report("race_decided");
            SetPhase(EPhase::DECIDED);
        } else if (++s_armedFrames >= ARMED_MAX_FRAMES) {
            Report("end_failed");
            SetPhase(EPhase::IDLE);
        }
        return;

    case EPhase::IDLE:
    case EPhase::DECIDED:
        return;
    }
}

} // namespace wwfc::mkw::RaceControl

#endif // RMC
