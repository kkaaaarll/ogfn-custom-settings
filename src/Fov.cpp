#include "pch.h"
#include "Fov.h"
#include "Engine1241.h"
#include "CustomSettings.h"
#include "SettingsTab.h"
#include "Crosshair.h"
#include "BuildTweaks.h"
#include "PreferredSlots.h"
#include <cmath>

using namespace Engine1241;

namespace
{
    constexpr int GetFOVAngleIndex = 0x6C0 / 8;
    constexpr uint32_t PlayerPlayerController = 0x30;
    constexpr uint32_t ControllerCameraManager = 0x2B0;
    constexpr uint32_t CameraManagerOwner = 0x218;
    constexpr uint32_t ControllerMyHUD = 0x2A8;
    constexpr float GameFOV = 80.f;

    constexpr uint32_t ControllerInputYawScale = 0x424, ControllerInputPitchScale = 0x428;
    constexpr uint32_t ControllerAcknowledgedPawn = 0x298;
    constexpr uint32_t PawnCurrentWeapon = 0x588;

    constexpr uint32_t ControllerSupportQuickEdit = 0x1EB8;
    constexpr uint32_t ControllerQuickEditEnabled = 0x1EB9;
    constexpr uint32_t AthenaQuickEditPatterns = 0x3288;

    constexpr int AddPitchInputIndex = 0xB88 / 8, AddYawInputIndex = 0xB90 / 8;
    struct FLookPair { uint64_t Pitch, Yaw; };
    constexpr FLookPair KnownLookInput[] = { { 0x43A9ED0, 0x43A9F70 }, { 0x194C4E0, 0x194D7D0 } };

    UObj* volatile BuildToolClass = nullptr;
    UObj* volatile EditToolClass = nullptr;
    UObj* volatile FortControllerClass = nullptr;
    UObj* volatile AthenaControllerClass = nullptr;
    volatile bool bInMatch = false;

    using AddInputFn = void(__fastcall*)(UObj*, float);
    struct FLookHook { void** VTable; AddInputFn Yaw, Pitch; };
    FLookHook LookHooks[8]{};
    volatile long HookedControllerCount = 0;

    FLookHook* LookHookFor(UObj* Controller)
    {
        for (long i = 0; i < HookedControllerCount; i++)
            if (LookHooks[i].VTable == Controller->VTable)
                return &LookHooks[i];
        return &LookHooks[0];
    }
    void** MismatchLoggedFor = nullptr;

    float LookMultiplier(UObj* Controller)
    {
        __try
        {
            auto& S = Tellurium::CustomSettings::Settings;
            if (S.BuildSensitivity == 100.f && S.EditSensitivity == 100.f)
                return 1.f;
            auto Pawn = *(uint8_t**)((uint8_t*)Controller + ControllerAcknowledgedPawn);
            auto Weapon = Pawn ? *(UObj**)(Pawn + PawnCurrentWeapon) : nullptr;
            if (!Weapon)
                return 1.f;
            if (EditToolClass && IsA(Weapon, EditToolClass))
                return S.EditSensitivity / 100.f;
            if (BuildToolClass && IsA(Weapon, BuildToolClass))
                return S.BuildSensitivity / 100.f;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {}
        return 1.f;
    }

    void __fastcall AddYawHook(UObj* Controller, float Value)
    {
        LookHookFor(Controller)->Yaw(Controller, Value * LookMultiplier(Controller));
    }

    void __fastcall AddPitchHook(UObj* Controller, float Value)
    {
        LookHookFor(Controller)->Pitch(Controller, Value * LookMultiplier(Controller));
    }

    void WriteSlot(void** VTable, int Index, void* Value)
    {
        DWORD OldProtect;
        VirtualProtect(&VTable[Index], sizeof(void*), PAGE_READWRITE, &OldProtect);
        VTable[Index] = Value;
        VirtualProtect(&VTable[Index], sizeof(void*), OldProtect, &OldProtect);
    }

    void HookLookInput(UObj* Controller)
    {
        void** VTable = Controller->VTable;
        if (VTable[AddYawInputIndex] == (void*)&AddYawHook || HookedControllerCount >= 8)
            return;
        bool bKnown = false;
        for (auto& Pair : KnownLookInput)
            if (VTable[AddYawInputIndex] == At<void*>(Pair.Yaw) && VTable[AddPitchInputIndex] == At<void*>(Pair.Pitch))
                bKnown = true;
        if (!bKnown)
        {
            if (MismatchLoggedFor != VTable)
                Log("[Sens] this controller's look input functions aren't the expected ones, using the look scale instead");
            MismatchLoggedFor = VTable;
            return;
        }
        LookHooks[HookedControllerCount] = { VTable, (AddInputFn)VTable[AddYawInputIndex], (AddInputFn)VTable[AddPitchInputIndex] };
        InterlockedIncrement(&HookedControllerCount);
        WriteSlot(VTable, AddYawInputIndex, (void*)&AddYawHook);
        WriteSlot(VTable, AddPitchInputIndex, (void*)&AddPitchHook);
        Log("[Sens] build and edit sensitivity scale the look input directly (controller vtable module+0x%llX)",
            (unsigned long long)((uintptr_t)VTable - Base));
    }

    struct
    {
        uint8_t* Controller = nullptr;
        float BaseYaw = 0, BasePitch = 0;
        float WrittenYaw = 0, WrittenPitch = 0;
        bool bApplied = false;
    } Look;

    void UpdateLookScaleFallback(uint8_t* Controller)
    {
        if (Controller != Look.Controller)
            Look = {}, Look.Controller = Controller;
        auto& YawScale = *(float*)(Controller + ControllerInputYawScale);
        auto& PitchScale = *(float*)(Controller + ControllerInputPitchScale);
        if (Look.bApplied && (YawScale != Look.WrittenYaw || PitchScale != Look.WrittenPitch))
            Look.bApplied = false;
        if (!Look.bApplied)
            Look.BaseYaw = YawScale, Look.BasePitch = PitchScale;

        bool bHooked = ((UObj*)Controller)->VTable[AddYawInputIndex] == (void*)&AddYawHook;
        float Multiplier = bHooked ? 1.f : LookMultiplier((UObj*)Controller);
        if (Multiplier != 1.f)
        {
            YawScale = Look.BaseYaw * Multiplier;
            PitchScale = Look.BasePitch * Multiplier;
            Look.WrittenYaw = YawScale, Look.WrittenPitch = PitchScale;
            Look.bApplied = true;
        }
        else if (Look.bApplied)
        {
            YawScale = Look.BaseYaw, PitchScale = Look.BasePitch;
            Look.bApplied = false;
        }
    }

    constexpr uint32_t CharacterMovementOffset = 0x280;
    constexpr uint32_t ControllerControlRotation = 0x280;
    constexpr uint32_t MovementVelocity = 0xC4;
    constexpr int ConsumeInputIndex = 0x570 / 8;
    constexpr int MaxSpeedIndex = 0x3F0 / 8;
    constexpr int AccelerationIndex = 0x900 / 8;

    struct FVec3 { float X, Y, Z; };
    using ConsumeInputFn = FVec3*(__fastcall*)(UObj*, FVec3*);
    using MaxSpeedFn = float(__fastcall*)(UObj*);
    using AccelerationFn = FVec3*(__fastcall*)(UObj*, FVec3*, const FVec3*);
    struct FMovementHook
    {
        void** VTable; ConsumeInputFn Consume; MaxSpeedFn MaxSpeed;
        AccelerationFn Acceleration, AccelerationParent;
    };
    FMovementHook MovementHooks[8]{};
    volatile long MovementHookCount = 0;
    UObj* volatile LocalMovement = nullptr;
    uint8_t* volatile LocalController = nullptr;

    float MapAngle(float Angle, const float* A, const float* B)
    {
        for (int i = 0; i < 4; i++)
        {
            float Lo = A[i] < A[i + 1] ? A[i] : A[i + 1], Hi = A[i] < A[i + 1] ? A[i + 1] : A[i];
            if (Angle >= Lo && Angle <= Hi && Hi > Lo)
                return B[i] + (Angle - A[i]) / (A[i + 1] - A[i]) * (B[i + 1] - B[i]);
        }
        return Angle;
    }

    void RotateMovement(FVec3& V, bool bBack = false)
    {
        auto& S = Tellurium::CustomSettings::Settings;
        auto Controller = LocalController;
        if (!S.bUseCustomDiagonals || !Controller)
            return;
        float Yaw = *(float*)(Controller + ControllerControlRotation + 4) * 0.017453292f;
        float Sin = sinf(Yaw), Cos = cosf(Yaw);
        float Forward = V.X * Cos + V.Y * Sin;
        float Right = -V.X * Sin + V.Y * Cos;
        float Magnitude = sqrtf(Forward * Forward + Right * Right);
        if (!(Magnitude > 0.01f) || fabsf(Right) < 0.01f * Magnitude)
            return;
        float Angle = atan2f(fabsf(Right), Forward) * 57.29578f;
        const float From[] = { 0.f, 45.f, 90.f, 135.f, 180.f };
        const float To[] = { 0.f, (float)S.ForwardDiagonalAngle, (float)S.StrafeAngle, (float)S.BackwardDiagonalAngle, 180.f };
        Angle = bBack ? MapAngle(Angle, To, From) : MapAngle(Angle, From, To);
        float Radians = Angle * 0.017453292f;
        float LocalForward = cosf(Radians) * Magnitude;
        float LocalRight = (Right > 0.f ? 1.f : -1.f) * sinf(Radians) * Magnitude;
        V.X = Cos * LocalForward - Sin * LocalRight;
        V.Y = Sin * LocalForward + Cos * LocalRight;
    }

    const FMovementHook& MovementHookFor(UObj* Movement)
    {
        for (long i = 0; i < MovementHookCount; i++)
            if (MovementHooks[i].VTable == Movement->VTable)
                return MovementHooks[i];
        return MovementHooks[0];
    }

    float CameraAngle(const FVec3& V)
    {
        auto Controller = LocalController;
        if (!Controller)
            return 0.f;
        float Yaw = *(float*)(Controller + ControllerControlRotation + 4) * 0.017453292f;
        float Forward = V.X * cosf(Yaw) + V.Y * sinf(Yaw), Right = -V.X * sinf(Yaw) + V.Y * cosf(Yaw);
        return atan2f(fabsf(Right), Forward) * 57.29578f;
    }

    FVec3* __fastcall ConsumeInputHook(UObj* Movement, FVec3* Out)
    {
        auto Result = MovementHookFor(Movement).Consume(Movement, Out);
        if (Movement == LocalMovement && Result)
        {
            __try
            {
                FVec3 Pressed = *Result;
                RotateMovement(*Result);
                static ULONGLONG NextLog = 0;
                static int Logs = 0;
                auto& V = *(FVec3*)((uint8_t*)Movement + MovementVelocity);
                ULONGLONG Now = GetTickCount64();
                float PressedAngle = CameraAngle(Pressed);
                if (Tellurium::CustomSettings::Settings.bUseCustomDiagonals && Now >= NextLog && Logs < 120 &&
                    PressedAngle > 10.f && PressedAngle < 170.f && V.X * V.X + V.Y * V.Y > 100.f)
                {
                    NextLog = Now + 1000;
                    Logs++;
                    Log("[Movement] pressed %.0f deg, given %.0f deg, moving %.0f deg at %.0f u/s", PressedAngle,
                        CameraAngle(*Result), CameraAngle(V), sqrtf(V.X * V.X + V.Y * V.Y));
                }
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {}
        }
        return Result;
    }

    float __fastcall MaxSpeedHook(UObj* Movement)
    {
        MaxSpeedFn Original = MovementHookFor(Movement).MaxSpeed;
        if (Movement != LocalMovement || !Tellurium::CustomSettings::Settings.bUseCustomDiagonals)
            return Original(Movement);
        auto& Velocity = *(FVec3*)((uint8_t*)Movement + MovementVelocity);
        FVec3 Saved = Velocity;
        __try { RotateMovement(Velocity, true); }
        __except (EXCEPTION_EXECUTE_HANDLER) {}
        float Speed = Original(Movement);
        Velocity = Saved;
        return Speed;
    }

    FVec3* __fastcall AccelerationHook(UObj* Movement, FVec3* Out, const FVec3* In)
    {
        auto& Hook = MovementHookFor(Movement);
        if (Movement != LocalMovement || !In || !Tellurium::CustomSettings::Settings.bUseCustomDiagonals)
            return Hook.Acceleration(Movement, Out, In);
        FVec3 Pressed = *In;
        __try { RotateMovement(Pressed, true); }
        __except (EXCEPTION_EXECUTE_HANDLER) {}
        auto Result = (Hook.AccelerationParent ? Hook.AccelerationParent : Hook.Acceleration)(Movement, Out, &Pressed);
        if (Result)
        {
            __try { RotateMovement(*Result); }
            __except (EXCEPTION_EXECUTE_HANDLER) {}
        }
        return Result;
    }

    AccelerationFn AccelerationParentOf(void* Function)
    {
        static const uint8_t Start[] = { 0x48, 0x89, 0x5C, 0x24, 0x10, 0x57, 0x48, 0x81, 0xEC, 0x90, 0x00, 0x00, 0x00 };
        auto Code = (uint8_t*)Function;
        if (!Code || memcmp(Code, Start, sizeof(Start)) != 0 || Code[0x1B] != 0xE8)
            return nullptr;
        return (AccelerationFn)(Code + 0x20 + *(int32_t*)(Code + 0x1C));
    }

    void HookMovement(uint8_t* Controller)
    {
        auto Pawn = *(uint8_t**)(Controller + ControllerAcknowledgedPawn);
        auto Movement = Pawn ? *(UObj**)(Pawn + CharacterMovementOffset) : nullptr;
        if (!Movement || !Movement->VTable || ((uintptr_t)Movement & 7))
            return;
        if (Movement->Outer != (UObj*)Pawn)
            return;
        LocalController = Controller;
        LocalMovement = Movement;
        void** VTable = Movement->VTable;
        if (VTable[ConsumeInputIndex] == (void*)&ConsumeInputHook || MovementHookCount >= 8)
            return;
        auto Acceleration = (AccelerationFn)VTable[AccelerationIndex];
        auto Parent = AccelerationParentOf((void*)Acceleration);
        MovementHooks[MovementHookCount] = { VTable, (ConsumeInputFn)VTable[ConsumeInputIndex], (MaxSpeedFn)VTable[MaxSpeedIndex],
            Acceleration, Parent };
        InterlockedIncrement(&MovementHookCount);
        WriteSlot(VTable, ConsumeInputIndex, (void*)&ConsumeInputHook);
        WriteSlot(VTable, MaxSpeedIndex, (void*)&MaxSpeedHook);
        WriteSlot(VTable, AccelerationIndex, (void*)&AccelerationHook);
        if (!Parent)
            Log("[Movement] the sprint's sideways cut isn't the expected code (module+0x%llX): sprinting still bends diagonals",
                (unsigned long long)((uintptr_t)Acceleration - Base));
        Log("[Movement] custom diagonals hooked on the movement component (module+0x%llX)",
            (unsigned long long)((uintptr_t)VTable - Base));
    }

    struct
    {
        uint8_t* Controller = nullptr;
        bool OriginalSupport = false, OriginalEnabled = false;
        bool bOwned = false;
    } QuickEdit;

    void LogQuickEditPatterns(uint8_t* Controller)
    {
        if (!AthenaControllerClass || !IsA((UObj*)Controller, AthenaControllerClass))
            return;
        static uint8_t* LoggedFor = nullptr;
        if (LoggedFor == Controller)
            return;
        LoggedFor = Controller;
        auto Count = [&](int Index) { return *(int32_t*)(Controller + AthenaQuickEditPatterns + Index * 0x10 + 8); };
        Log("[Edit] Simple Edit patterns: %d wall, %d floor, %d roof, %d stairs", Count(0), Count(1), Count(2), Count(3));
    }

    void ApplySimpleEdit(uint8_t* Controller)
    {
        if (!FortControllerClass || !IsA((UObj*)Controller, FortControllerClass))
            return;
        auto& Support = *(bool*)(Controller + ControllerSupportQuickEdit);
        auto& Enabled = *(bool*)(Controller + ControllerQuickEditEnabled);
        if (Controller != QuickEdit.Controller)
            QuickEdit = {}, QuickEdit.Controller = Controller, QuickEdit.OriginalSupport = Support, QuickEdit.OriginalEnabled = Enabled;

        if (Tellurium::CustomSettings::Settings.bSimpleEdit)
        {
            if (Tellurium::BuildTweaks::QuickEditPaused())
                return;
            if (!Support || !Enabled)
            {
                if (!QuickEdit.bOwned)
                    Log("[Edit] Simple Edit on (game had support %d, enabled %d)", QuickEdit.OriginalSupport, QuickEdit.OriginalEnabled);
                Support = true, Enabled = true;
            }
            QuickEdit.bOwned = true;
            LogQuickEditPatterns(Controller);
        }
        else if (QuickEdit.bOwned)
        {
            Support = QuickEdit.OriginalSupport, Enabled = QuickEdit.OriginalEnabled;
            QuickEdit.bOwned = false;
            Log("[Edit] Simple Edit off");
        }
    }

    using GetFOVAngleFn = float(__fastcall*)(UObj*);
    struct FPatchedVTable { void** VTable; GetFOVAngleFn Original; };
    FPatchedVTable Patched[16]{};
    volatile long PatchedCount = 0;

    LONGLONG PerfFrequency = 0, LastFrameWork = 0, NextPerfLog = 0;
    enum EPerfPart { PerfSettings, PerfMovement, PerfSlots, PerfCamera, PerfPartCount };
    const char* const PerfNames[PerfPartCount] = { "settings", "movement", "slots", "camera hook" };
    LONGLONG PerfTime[PerfPartCount]{};
    LONGLONG PerfMax[PerfPartCount]{};
    long PerfCalls = 0, PerfRuns = 0;

    void AddPerf(int Part, LONGLONG Spent)
    {
        PerfTime[Part] += Spent;
        if (Spent > PerfMax[Part])
            PerfMax[Part] = Spent;
    }

    LONGLONG Ticks()
    {
        LARGE_INTEGER Value;
        QueryPerformanceCounter(&Value);
        return Value.QuadPart;
    }

    void RunFrameWork()
    {
        if (!PerfFrequency)
        {
            LARGE_INTEGER F;
            QueryPerformanceFrequency(&F);
            PerfFrequency = F.QuadPart;
            NextPerfLog = Ticks() + PerfFrequency * 10;
        }
        PerfCalls++;
        LONGLONG Now = Ticks();
        if (Now - LastFrameWork >= PerfFrequency / 500)
        {
            LastFrameWork = Now;
            PerfRuns++;
            LONGLONG T = Ticks(), Next;
            auto Lap = [&](int Part) { Next = Ticks(); AddPerf(Part, Next - T); T = Next; };
            Tellurium::SettingsTab::GameThreadTick(); Lap(PerfSettings);
            Tellurium::SettingsTab::MovementTick(); Lap(PerfMovement);
            Tellurium::PreferredSlots::Tick(); Lap(PerfSlots);
        }
        if (Now >= NextPerfLog)
        {
            double Seconds = 10.0, ToMs = 1000.0 / (double)PerfFrequency;
            double Runs = PerfRuns ? (double)PerfRuns : 1.0;
            double Calls = PerfCalls ? (double)PerfCalls : 1.0;
            char Parts[900] = "";
            size_t Used = 0;
            for (int i = 0; i < PerfPartCount; i++)
            {
                double Average = PerfTime[i] * ToMs / (i == PerfCamera ? Calls : Runs);
                int Wrote = snprintf(Parts + Used, sizeof(Parts) - Used, " | %s avg %.3f ms max %.2f", PerfNames[i], Average, PerfMax[i] * ToMs);
                if (Wrote > 0 && (size_t)Wrote < sizeof(Parts) - Used)
                    Used += (size_t)Wrote;
            }
            Log("[Perf] camera calls %.0f/s, frame work %.0f/s%s", PerfCalls / Seconds, PerfRuns / Seconds, Parts);
            PerfCalls = PerfRuns = 0;
            for (int i = 0; i < PerfPartCount; i++)
                PerfTime[i] = PerfMax[i] = 0;
            NextPerfLog = Now + PerfFrequency * 10;
        }
    }

    float __fastcall GetFOVAngleHook(UObj* CameraManager)
    {
        GetFOVAngleFn Original = nullptr;
        for (long i = 0; i < PatchedCount; i++)
            if (Patched[i].VTable == CameraManager->VTable)
                Original = Patched[i].Original;
        if (!Original)
            Original = Patched[0].Original;

        RunFrameWork();
        LONGLONG CameraStart = Ticks();
        __try
        {
            auto Controller = *(uint8_t**)((uint8_t*)CameraManager + CameraManagerOwner);
            if (Controller)
            {
                ApplySimpleEdit(Controller);
                if (FortControllerClass && IsA((UObj*)Controller, FortControllerClass))
                    Tellurium::BuildTweaks::ControllerTick(Controller);
                UpdateLookScaleFallback(Controller);
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {}
        AddPerf(PerfCamera, Ticks() - CameraStart);

        float GameValue = Original(CameraManager);
        float FOV = GameValue;
        auto& S = Tellurium::CustomSettings::Settings;
        if (S.bCustomFOV && FOV > 1.f)
        {
            FOV *= S.FOV / GameFOV;
            FOV = FOV < 5.f ? 5.f : FOV > 170.f ? 170.f : FOV;
        }

        static UObj* LoggedFor = nullptr;
        if (bInMatch && CameraManager != LoggedFor)
        {
            LoggedFor = CameraManager;
            Log("[Fov] in a match: Custom FOV %s, slider %.0f, game FOV %.1f -> %.1f",
                S.bCustomFOV ? "on" : "off", S.FOV, GameValue, FOV);
        }
        return FOV;
    }

    void PatchCameraManager(UObj* CameraManager)
    {
        void** VTable = CameraManager->VTable;
        if (VTable[GetFOVAngleIndex] == (void*)&GetFOVAngleHook || PatchedCount >= 16)
            return;

        Patched[PatchedCount] = { VTable, (GetFOVAngleFn)VTable[GetFOVAngleIndex] };
        InterlockedIncrement(&PatchedCount);
        WriteSlot(VTable, GetFOVAngleIndex, (void*)&GetFOVAngleHook);
        Log("[Fov] hooked GetFOVAngle on a camera manager vtable");
    }

    void Tick()
    {
        __try
        {
            auto CurrentWorld = Engine1241::World();
            bInMatch = CurrentWorld && !NameIs(CurrentWorld->Name, L"Frontend");

            auto Player = (uint8_t*)LocalPlayer();
            auto Controller = Player ? *(UObj**)(Player + PlayerPlayerController) : nullptr;
            if (!Controller || !Controller->VTable)
                return;
            auto CameraManager = *(UObj**)((uint8_t*)Controller + ControllerCameraManager);
            if (CameraManager && CameraManager->VTable)
                PatchCameraManager(CameraManager);
            HookLookInput(Controller);
            HookMovement((uint8_t*)Controller);
            if (FortControllerClass && IsA(Controller, FortControllerClass))
                Tellurium::BuildTweaks::HookController(Controller);
            auto HUD = *(UObj**)((uint8_t*)Controller + ControllerMyHUD);
            if (HUD && HUD->VTable)
                Tellurium::Crosshair::Attach(HUD);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {}
    }

    DWORD WINAPI FovThread(LPVOID)
    {
        while (true)
        {
            if (!BuildToolClass) BuildToolClass = FindClass(L"FortWeap_BuildingTool");
            if (!EditToolClass) EditToolClass = FindClass(L"FortWeap_EditingTool");
            if (!FortControllerClass) FortControllerClass = FindClass(L"FortPlayerController");
            if (!AthenaControllerClass) AthenaControllerClass = FindClass(L"FortPlayerControllerAthena");
            Tellurium::PreferredSlots::Prepare();
            Tick();
            Sleep(500);
        }
        return 0;
    }
}

bool Tellurium::Fov::InMatch()
{
    return bInMatch;
}

bool Tellurium::Fov::Start()
{
    if (!IsSupported())
        return false;
    Log("[Shatter] 12.41 DLL built " __DATE__ " " __TIME__);
    Tellurium::CustomSettings::Load();
    CreateThread(0, 0, FovThread, 0, 0, 0);
    return true;
}
