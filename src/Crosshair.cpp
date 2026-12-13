#include "pch.h"
#include "Crosshair.h"
#include "CustomSettings.h"
#include "Fov.h"
#include <cmath>

using namespace Engine1241;

namespace
{
    constexpr uint32_t HUDCanvas = 0x268;

    struct FVector2D { float X, Y; };
    struct FLinearColor { float R, G, B, A; };
    struct FDrawLineParams { FVector2D A; FVector2D B; float Thickness; FLinearColor Color; };
    struct FDrawHUDParams { int32_t SizeX, SizeY; };

    using ProcessEventFn = void(__fastcall*)(UObj*, UObj*, void*);
    struct FHooked { void** VTable; ProcessEventFn Original; };
    FHooked Hooked[8]{};
    volatile long HookedCount = 0;

    UObj* volatile DrawHUDFunction = nullptr;
    UObj* volatile DrawLineFunction = nullptr;
    volatile bool bLoggedFirstDraw = false;

    void Line(UObj* Canvas, float X1, float Y1, float X2, float Y2, float Thickness, const FLinearColor& Color)
    {
        FDrawLineParams Params{ { X1, Y1 }, { X2, Y2 }, Thickness, Color };
        ProcessEvent(Canvas, DrawLineFunction, &Params);
    }

    void Dot(UObj* Canvas, float X, float Y, float Half, const FLinearColor& Color)
    {
        Line(Canvas, X - Half, Y, X + Half, Y, Half * 2.f, Color);
    }

    void Circle(UObj* Canvas, float X, float Y, float Radius, float Thickness, const FLinearColor& Color)
    {
        constexpr int Segments = 32;
        for (int i = 0; i < Segments; i++)
        {
            float A1 = 6.2831853f * i / Segments, A2 = 6.2831853f * (i + 1) / Segments;
            Line(Canvas, X + cosf(A1) * Radius, Y + sinf(A1) * Radius, X + cosf(A2) * Radius, Y + sinf(A2) * Radius, Thickness, Color);
        }
    }

    void DrawShape(UObj* Canvas, float CX, float CY, float Scale, bool bOutline)
    {
        auto& S = Tellurium::CustomSettings::Settings;
        float Size = S.CrosshairSize * Scale;
        float Thickness = (S.CrosshairThickness * Scale) < 1.f ? 1.f : S.CrosshairThickness * Scale;
        float Gap = S.CrosshairGap * Scale;
        float Grow = bOutline ? (Scale < 1.f ? 1.f : Scale) : 0.f;
        FLinearColor Color = bOutline ? FLinearColor{ 0.f, 0.f, 0.f, 0.85f * S.CrosshairColor[3] }
            : FLinearColor{ S.CrosshairColor[0], S.CrosshairColor[1], S.CrosshairColor[2], S.CrosshairColor[3] };
        float T = Thickness + Grow * 2.f;
        auto Style = (Tellurium::CustomSettings::CrosshairStyle)S.CrosshairStyle;

        if (Style == Tellurium::CustomSettings::CrosshairStyle::Cross || Style == Tellurium::CustomSettings::CrosshairStyle::CrossAndDot)
        {
            float Near = Gap - Grow, Far = Gap + Size + Grow;
            Line(Canvas, CX - Far, CY, CX - Near, CY, T, Color);
            Line(Canvas, CX + Near, CY, CX + Far, CY, T, Color);
            Line(Canvas, CX, CY - Far, CX, CY - Near, T, Color);
            Line(Canvas, CX, CY + Near, CX, CY + Far, T, Color);
        }
        if (Style == Tellurium::CustomSettings::CrosshairStyle::Dot || Style == Tellurium::CustomSettings::CrosshairStyle::CrossAndDot)
            Dot(Canvas, CX, CY, Thickness * 0.5f + (Style == Tellurium::CustomSettings::CrosshairStyle::Dot ? Scale : 0.f) + Grow, Color);
        if (Style == Tellurium::CustomSettings::CrosshairStyle::Circle)
        {
            Circle(Canvas, CX, CY, Gap + Size * 0.5f, T, Color);
        }
    }

    void Draw(UObj* HUD, const FDrawHUDParams* Params)
    {
        auto& S = Tellurium::CustomSettings::Settings;
        if (!S.bCrosshair || !Tellurium::Fov::InMatch() || !DrawLineFunction || !Params)
            return;
        auto Canvas = *(UObj**)((uint8_t*)HUD + HUDCanvas);
        if (!Canvas || Params->SizeX <= 0 || Params->SizeY <= 0)
            return;
        float Scale = Params->SizeY / 1080.f;
        float CX = floorf(Params->SizeX * 0.5f), CY = floorf(Params->SizeY * 0.5f);
        if (S.bCrosshairOutline)
            DrawShape(Canvas, CX, CY, Scale, true);
        DrawShape(Canvas, CX, CY, Scale, false);
        if (!bLoggedFirstDraw)
        {
            bLoggedFirstDraw = true;
            Log("[Crosshair] drawing on the HUD canvas (%dx%d)", Params->SizeX, Params->SizeY);
        }
    }

    void __fastcall HUDProcessEventHook(UObj* Object, UObj* Function, void* Params)
    {
        ProcessEventFn Original = nullptr;
        for (long i = 0; i < HookedCount; i++)
            if (Hooked[i].VTable == Object->VTable)
                Original = Hooked[i].Original;
        if (!Original)
            Original = Hooked[0].Original;
        Original(Object, Function, Params);
        if (Function && Function == DrawHUDFunction)
        {
            __try { Draw(Object, (const FDrawHUDParams*)Params); }
            __except (EXCEPTION_EXECUTE_HANDLER) {}
        }
    }
}

void Tellurium::Crosshair::Attach(UObj* HUD)
{
    if (!DrawHUDFunction) DrawHUDFunction = FindFunction(L"ReceiveDrawHUD", L"HUD");
    if (!DrawLineFunction) DrawLineFunction = FindFunction(L"K2_DrawLine", L"Canvas");
    if (!DrawHUDFunction || !DrawLineFunction)
        return;

    void** VTable = HUD->VTable;
    if (VTable[ProcessEventIndex] == (void*)&HUDProcessEventHook || HookedCount >= 8)
        return;
    Hooked[HookedCount] = { VTable, (ProcessEventFn)VTable[ProcessEventIndex] };
    InterlockedIncrement(&HookedCount);
    DWORD OldProtect;
    VirtualProtect(&VTable[ProcessEventIndex], sizeof(void*), PAGE_READWRITE, &OldProtect);
    VTable[ProcessEventIndex] = (void*)&HUDProcessEventHook;
    VirtualProtect(&VTable[ProcessEventIndex], sizeof(void*), OldProtect, &OldProtect);
    Log("[Crosshair] hooked the HUD (module+0x%llX)", (unsigned long long)((uintptr_t)VTable - Base));
}
