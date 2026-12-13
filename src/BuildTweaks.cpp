#include "pch.h"
#include "BuildTweaks.h"
#include "CustomSettings.h"
#include "SimpleEdit.h"
#include <Xinput.h>

#pragma comment(lib, "xinput.lib")

using namespace Engine1241;

namespace
{
    constexpr uint32_t ControllerBuildPreview = 0x1168;
    constexpr uint32_t ControllerEditingBuilding = 0x1438;
    constexpr int BlockEditIndex = 0x1A50 / 8;
    constexpr int IsEditingIndex = 0x1958 / 8;
    constexpr int BuildingResetIndex = 0xC20 / 8;
    constexpr uint64_t ConfirmEditRva = 0x22F4500;
    constexpr uint32_t ControllerQuickEditEnabled = 0x1EB9;

    struct FSlotHooks
    {
        void** VTables[16]{};
        void* Originals[16]{};
        volatile long Count = 0;

        void* Original(void** VTable)
        {
            for (long i = 0; i < Count; i++)
                if (VTables[i] == VTable)
                    return Originals[i];
            return Count ? Originals[0] : nullptr;
        }

        bool Hook(void** VTable, int Index, void* Hook)
        {
            if (VTable[Index] == Hook || Count >= 16)
                return false;
            VTables[Count] = VTable;
            Originals[Count] = VTable[Index];
            InterlockedIncrement(&Count);
            DWORD OldProtect;
            VirtualProtect(&VTable[Index], sizeof(void*), PAGE_READWRITE, &OldProtect);
            VTable[Index] = Hook;
            VirtualProtect(&VTable[Index], sizeof(void*), OldProtect, &OldProtect);
            return true;
        }
    };

    FSlotHooks BlockEditHooks;
    using BlockEditFn = bool(__fastcall*)(UObj*, UObj*);

    volatile bool bQuickEditPaused = false;
    ULONGLONG QuickEditPausedAt = 0;

    int StructureKind(UObj* Building)
    {
        static UObj* Kinds[4]{};
        static const wchar_t* Names[4] = { L"BuildingWall", L"BuildingFloor", L"BuildingRoof", L"BuildingStairs" };
        for (int i = 0; i < 4; i++)
        {
            if (!Kinds[i])
                Kinds[i] = FindClass(Names[i]);
            if (Kinds[i] && IsA(Building, Kinds[i]))
                return i;
        }
        return -1;
    }

    void PauseQuickEditForOtherPiece(UObj* Controller, UObj* Building)
    {
        if (!Tellurium::CustomSettings::Settings.bSimpleEdit)
            return;
        if (Tellurium::SimpleEdit::Begin(Controller, Building))
        {
            *((uint8_t*)Controller + ControllerQuickEditEnabled) = 0;
            bQuickEditPaused = true;
            QuickEditPausedAt = GetTickCount64();
            return;
        }
        auto Preview = *(UObj**)((uint8_t*)Controller + ControllerBuildPreview);
        if (!Preview || Preview == Building)
            return;
        int InHand = StructureKind(Preview), Target = StructureKind(Building);
        if (InHand < 0 || Target < 0 || InHand == Target)
            return;
        *((uint8_t*)Controller + ControllerQuickEditEnabled) = 0;
        bQuickEditPaused = true;
        QuickEditPausedAt = GetTickCount64();
        static int Logged = 0;
        if (Logged < 3)
            Logged++, Log("[Edit] Simple Edit off for this edit: piece in hand is kind %d, structure is kind %d", InHand, Target);
    }

    bool __fastcall BlockEditHook(UObj* Controller, UObj* Building)
    {
        bool bPreEdit = Tellurium::CustomSettings::Settings.bDisablePreEdits && Building
            && Building == *(UObj**)((uint8_t*)Controller + ControllerBuildPreview);
        if (!bPreEdit)
        {
            __try { PauseQuickEditForOtherPiece(Controller, Building); }
            __except (EXCEPTION_EXECUTE_HANDLER) {}
        }
        if (bPreEdit)
        {
            static bool bLogged = false;
            if (!bLogged)
                bLogged = true, Log("[Edit] blocked a pre-edit (Disable Pre-Edits)");
            return true;
        }
        return ((BlockEditFn)BlockEditHooks.Original(Controller->VTable))(Controller, Building);
    }

    FSlotHooks ResetHooks;
    using ResetFn = uint64_t(__fastcall*)(UObj*, void*, void*, void*);

    constexpr int PadFirst = 256, PadKeys = 18, KeyCount = PadFirst + PadKeys;
    ULONGLONG KeyPressedAt[KeyCount]{};
    bool KeyDown[KeyCount]{};
    UObj* EditingBuilding = nullptr;
    ULONGLONG EditingSince = 0;
    ULONGLONG EditEndedAt = 0;
    volatile int PendingResetKey = 0;
    UObj* PendingResetBuilding = nullptr;

    uint32_t PadDown = 0;
    uint32_t PadConnected = 0xF;
    ULONGLONG NextPadScan = 0;

    void ReadPads()
    {
        ULONGLONG Now = GetTickCount64();
        bool bScan = Now >= NextPadScan;
        if (bScan)
            NextPadScan = Now + 2000;
        uint32_t Down = 0;
        for (DWORD i = 0; i < XUSER_MAX_COUNT; i++)
        {
            if (!bScan && !(PadConnected & (1u << i)))
                continue;
            XINPUT_STATE State{};
            if (XInputGetState(i, &State) != ERROR_SUCCESS)
            {
                PadConnected &= ~(1u << i);
                continue;
            }
            PadConnected |= 1u << i;
            Down |= State.Gamepad.wButtons;
            if (State.Gamepad.bLeftTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD)
                Down |= 1u << 16;
            if (State.Gamepad.bRightTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD)
                Down |= 1u << 17;
        }
        PadDown = Down;
    }

    bool IsDown(int Key)
    {
        if (Key >= PadFirst)
            return (PadDown >> (Key - PadFirst)) & 1;
        return (GetAsyncKeyState(Key) & 0x8000) != 0;
    }

    uint64_t __fastcall ResetHook(UObj* Building, void* A, void* B, void* C)
    {
        uint64_t Result = ((ResetFn)ResetHooks.Original(Building->VTable))(Building, A, B, C);
        static int CallsLogged = 0;
        if (CallsLogged < 10)
        {
            CallsLogged++;
            ReadPads();
            Log("[Edit] reset action ran: setting %s, %s the edited building, %llu ms into the edit, last edit ended %llu ms before it, pad buttons 0x%X",
                Tellurium::CustomSettings::Settings.bResetOnRelease ? "on" : "off",
                Building == EditingBuilding ? "on" : "NOT on", GetTickCount64() - EditingSince,
                EditingSince - EditEndedAt, PadDown);
        }
        if (!Tellurium::CustomSettings::Settings.bResetOnRelease || Building != EditingBuilding)
            return Result;
        ULONGLONG Now = GetTickCount64();
        ReadPads();
        int Key = -1;
        ULONGLONG Latest = 0;
        for (int i = 1; i < KeyCount; i++)
        {
            if (!IsDown(i))
                continue;
            ULONGLONG PressedAt = KeyDown[i] ? KeyPressedAt[i] : Now;
            if (Now - PressedAt > (i >= PadFirst ? 1000u : 100u))
                continue;
            if (PressedAt >= Latest)
                Latest = PressedAt, Key = i;
        }
        if (Key < 0 && Now - EditingSince < 150)
            return Result;
        static int Logged = 0;
        if (Logged < 3)
            Logged++, Log("[Edit] reset pressed, confirming when key 0x%X is let go (Reset on Release)", Key < 0 ? 0 : Key);
        PendingResetKey = Key;
        PendingResetBuilding = Building;
        return Result;
    }
}

bool Tellurium::BuildTweaks::QuickEditPaused() { return bQuickEditPaused; }

void Tellurium::BuildTweaks::HookController(UObj* Controller)
{
    if (BlockEditHooks.Hook(Controller->VTable, BlockEditIndex, (void*)&BlockEditHook))
        Log("[Edit] watching edit starts (Disable Pre-Edits)");
}

void Tellurium::BuildTweaks::ControllerTick(uint8_t* Controller)
{
    __try
    {
        Tellurium::SimpleEdit::Tick(Controller);
        auto Building = *(UObj**)(Controller + ControllerEditingBuilding);
        static int LoggedSetting = -1;
        if (LoggedSetting != (int)Tellurium::CustomSettings::Settings.bResetOnRelease)
        {
            LoggedSetting = Tellurium::CustomSettings::Settings.bResetOnRelease;
            Log("[Edit] Reset on Release is %s", LoggedSetting ? "on" : "off");
        }
        bool bEditOpened = false;
        if (Building != EditingBuilding)
        {
            bEditOpened = Building && !EditingBuilding;
            if (!Building)
                EditEndedAt = GetTickCount64();
            EditingBuilding = Building;
            EditingSince = GetTickCount64();
            if (Building && Building->VTable && ResetHooks.Hook(Building->VTable, BuildingResetIndex, (void*)&ResetHook))
                Log("[Edit] watching the reset key on a building type (Reset on Release)");
        }
        if (bQuickEditPaused && !Building && GetTickCount64() - QuickEditPausedAt > 500)
            bQuickEditPaused = false;
        if (!Building)
        {
            PendingResetKey = 0;
            for (auto& Down : KeyDown)
                Down = false;
            return;
        }

        ULONGLONG Now = GetTickCount64();
        if (Tellurium::CustomSettings::Settings.bResetOnRelease)
        {
            ReadPads();
            for (int i = 1; i < KeyCount; i++)
            {
                bool bDown = IsDown(i);
                if (bDown && !KeyDown[i])
                    KeyPressedAt[i] = bEditOpened ? 0 : Now;
                KeyDown[i] = bDown;
            }
        }

        int Key = PendingResetKey;
        if (Key && (Key < 0 || !IsDown(Key)))
        {
            PendingResetKey = 0;
            auto IsEditing = (bool(__fastcall*)(UObj*))((UObj*)Controller)->VTable[IsEditingIndex];
            bool bConfirm = PendingResetBuilding == Building && IsEditing((UObj*)Controller);
            static int Logged = 0;
            if (Logged < 3)
                Logged++, Log("[Edit] reset key let go: %s", bConfirm ? "confirming the edit" : "edit already over, nothing to confirm");
            if (bConfirm)
                At<void(__fastcall*)(UObj*)>(ConfirmEditRva)((UObj*)Controller);
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { PendingResetKey = 0; }
}
