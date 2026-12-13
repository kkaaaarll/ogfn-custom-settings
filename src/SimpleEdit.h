#pragma once
#include "Engine1241.h"

namespace Tellurium
{
    namespace SimpleEdit
    {
        bool Begin(Engine1241::UObj* Controller, Engine1241::UObj* Building);

        void Tick(uint8_t* Controller);
    }
}
