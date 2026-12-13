#pragma once
#include "Engine1241.h"

namespace Tellurium
{
    namespace BuildTweaks
    {
        void HookController(Engine1241::UObj* Controller);
        void ControllerTick(uint8_t* Controller);
        bool QuickEditPaused();
    }
}
