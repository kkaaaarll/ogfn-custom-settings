#include "pch.h"
#include "PreferredSlots.h"
#include "CustomSettings.h"
#include "Engine1241.h"
#include "Fov.h"
#include <windows.h>
#include <cwchar>
#include <cwctype>

using namespace Engine1241;

namespace
{
    constexpr uint32_t LocalPlayerController = 0x30;
    constexpr uint32_t ControllerQuickBars = 0x1498;
    constexpr uint32_t QuickBarsPrimary = 0x220;
    constexpr uint32_t QuickBarFocusedSlot = 0x0;
    constexpr uint32_t QuickBarSlots = 0x10;
    constexpr uint32_t SlotSize = 0x28;
    constexpr uint32_t SlotFlags = 0x10;
    constexpr uint8_t SlotDirty = 0x02;
    constexpr uint32_t ControllerWorldInventory = 0x1700;
    constexpr uint32_t InventoryEntries = 0x228 + 0x108;
    constexpr uint32_t EntrySize = 0x150;
    constexpr uint32_t EntryDefinition = 0x18;
    constexpr uint32_t EntryGuid = 0x50;
    constexpr uint32_t ItemRarity = 0x50;
    constexpr uint32_t WeaponAmmoData = 0x950;
    constexpr int FirstSlot = 1, LastSlot = 5;

    enum EType { Unassigned, AssaultRifle, Shotgun, SMG, Pistol, SniperBow, Launcher, Utility, Consumable, TypeCount };
    const char* TypeNames[TypeCount] = { "Unassigned", "Assault Rifle", "Shotgun", "SMG", "Pistol", "Sniper/Bow", "Launcher", "Utility", "Consumable Item" };

    struct FGuid { uint32_t A, B, C, D; bool operator==(const FGuid& O) const { return A == O.A && B == O.B && C == O.C && D == O.D; } bool IsZero() const { return !(A | B | C | D); } };
    struct FArray { uint8_t* Data; int32_t Num, Max; };

    UObj* WeaponDefinitionClass = nullptr;
    UObj* AthenaControllerClass = nullptr;
    UObj* ForceUpdateFunc = nullptr;
    FGuid Known[LastSlot + 1]{};
    UObj* KnownController = nullptr;
    bool bWasInMatch = false;
    ULONGLONG PausedUntil = 0;

    bool Contains(const wchar_t* Text, const wchar_t* Word)
    {
        return wcsstr(Text, Word) != nullptr;
    }

    template <size_t N>
    bool ContainsAny(const wchar_t* Text, const wchar_t* const (&Words)[N])
    {
        for (auto Word : Words)
            if (Contains(Text, Word))
                return true;
        return false;
    }

    void LowerName(UObj* Object, wchar_t* Out, size_t Count)
    {
        NameToString(Object->Name, Out, Count);
        for (wchar_t* C = Out; *C; C++)
            *C = (wchar_t)towlower(*C);
    }

    EType TypeOf(UObj* Definition)
    {
        if (!Definition)
            return Unassigned;
        wchar_t Name[160];
        LowerName(Definition, Name, 160);
        static const wchar_t* const Ignored[] = { L"harvest", L"pickaxe", L"buildingitem", L"editingtool", L"trap" };
        if (ContainsAny(Name, Ignored))
            return Unassigned;
        static const wchar_t* const UtilityWords[] = { L"fishingrod", L"harpoon", L"launchpad", L"grappl", L"portafort", L"rift",
            L"bush", L"decoy", L"zipline", L"glider", L"flare", L"jumppad", L"bouncer", L"shockwave", L"grenade", L"c4", L"dynamite",
            L"sticky", L"clinger", L"bomb", L"throwable", L"gadget" };
        static const wchar_t* const ConsumableWords[] = { L"medkit", L"bandage", L"shield", L"purplestuff", L"slurp", L"chillbronco",
            L"flopper", L"fish", L"chug", L"heal", L"apple", L"banana", L"mushroom", L"consumable" };
        if (ContainsAny(Name, ConsumableWords) && !Contains(Name, L"fishingrod"))
            return Consumable;
        static const wchar_t* const LauncherWords[] = { L"launcher", L"rocket", L"rpg", L"missile" };
        if (ContainsAny(Name, LauncherWords) && !Contains(Name, L"launchpad"))
            return Launcher;
        if (ContainsAny(Name, UtilityWords))
            return Utility;

        static const wchar_t* const SmgWords[] = { L"smg", L"pdw", L"autoheavy", L"scavenger", L"suppressedsmg", L"rapidfire" };
        static const wchar_t* const PistolWords[] = { L"pistol", L"revolver", L"handcannon", L"sixshooter", L"deagle" };
        static const wchar_t* const SniperWords[] = { L"sniper", L"hunting", L"bow", L"crossbow" };
        if (!WeaponDefinitionClass)
            WeaponDefinitionClass = FindClass(L"FortWeaponItemDefinition");
        if (WeaponDefinitionClass && IsA(Definition, WeaponDefinitionClass))
        {
            wchar_t Ammo[192];
            NameToString(*(FName*)((uint8_t*)Definition + WeaponAmmoData + 0x10), Ammo, 192);
            for (wchar_t* C = Ammo; *C; C++)
                *C = (wchar_t)towlower(*C);
            if (Contains(Ammo, L"shells")) return Shotgun;
            if (ContainsAny(Name, SmgWords)) return SMG;
            if (ContainsAny(Name, PistolWords)) return Pistol;
            if (Contains(Ammo, L"rocket") || Contains(Ammo, L"explosive")) return Launcher;
            if (Contains(Ammo, L"medium")) return AssaultRifle;
            if (Contains(Ammo, L"light")) return SMG;
            if (Contains(Ammo, L"heavy") || Contains(Ammo, L"arrow")) return SniperBow;
        }
        if (Contains(Name, L"shotgun")) return Shotgun;
        if (ContainsAny(Name, SmgWords)) return SMG;
        if (ContainsAny(Name, PistolWords)) return Pistol;
        if (ContainsAny(Name, SniperWords)) return SniperBow;
        if (Contains(Name, L"assault") || Contains(Name, L"_ar_") || Contains(Name, L"minigun") || Contains(Name, L"lmg")) return AssaultRifle;
        return Unassigned;
    }

    int Rarity(UObj* Definition)
    {
        return Definition ? *((uint8_t*)Definition + ItemRarity) : 0;
    }

    bool SameItemKind(UObj* A, UObj* B)
    {
        if (!A || !B)
            return false;
        wchar_t NameA[160], NameB[160];
        LowerName(A, NameA, 160);
        LowerName(B, NameB, 160);
        auto CutA = wcsstr(NameA, L"_athena"), CutB = wcsstr(NameB, L"_athena");
        if (!CutA || !CutB)
            return false;
        *CutA = *CutB = 0;
        return wcscmp(NameA, NameB) == 0;
    }

    UObj* DefinitionOf(uint8_t* Controller, const FGuid& Guid)
    {
        auto Inventory = *(uint8_t**)(Controller + ControllerWorldInventory);
        if (!Inventory)
            return nullptr;
        auto Entries = (FArray*)(Inventory + InventoryEntries);
        if (!Entries->Data || Entries->Num <= 0 || Entries->Num > 256)
            return nullptr;
        for (int32_t i = 0; i < Entries->Num; i++)
        {
            auto Entry = Entries->Data + (size_t)i * EntrySize;
            if (*(FGuid*)(Entry + EntryGuid) == Guid)
                return *(UObj**)(Entry + EntryDefinition);
        }
        return nullptr;
    }

    FGuid FirstItem(uint8_t* Slot)
    {
        auto Items = (FArray*)Slot;
        return Items->Data && Items->Num > 0 ? *(FGuid*)Items->Data : FGuid{};
    }

    int SlotType(int Slot)
    {
        int Type = Tellurium::CustomSettings::Settings.LoadoutSlot[Slot - 1];
        return Type > Unassigned && Type < TypeCount ? Type : Unassigned;
    }

    void Swap(uint8_t* Bar, uint8_t* Slots, int From, int To)
    {
        auto A = Slots + (size_t)From * SlotSize, B = Slots + (size_t)To * SlotSize;
        uint8_t Items[16];
        memcpy(Items, A, 16);
        memcpy(A, B, 16);
        memcpy(B, Items, 16);
        uint8_t FlagsA = A[SlotFlags], FlagsB = B[SlotFlags];
        A[SlotFlags] = (uint8_t)((FlagsA & ~0x08) | (FlagsB & 0x08) | SlotDirty);
        B[SlotFlags] = (uint8_t)((FlagsB & ~0x08) | (FlagsA & 0x08) | SlotDirty);
        auto& Focused = *(int32_t*)(Bar + QuickBarFocusedSlot);
        if (Focused == From)
            Focused = To;
        else if (Focused == To)
            Focused = From;
    }

    void Refresh(UObj* Controller)
    {
        if (!ForceUpdateFunc)
            ForceUpdateFunc = FindFunction(L"ClientForceUpdateQuickbar", L"FortPlayerController");
        if (!ForceUpdateFunc)
            return;
        struct { uint8_t QuickBar; uint8_t Pad[15]; } Params{};
        ProcessEvent(Controller, ForceUpdateFunc, &Params);
    }

    int TargetSlot(uint8_t* Controller, const FGuid (&Now)[LastSlot + 1], int From, UObj* Definition, int Type, bool& bRaritySwap)
    {
        bRaritySwap = false;
        if (Type == Unassigned)
            return -1;
        int RarityTarget = -1;
        for (int Slot = FirstSlot; Slot <= LastSlot; Slot++)
        {
            if (SlotType(Slot) != Type)
                continue;
            if (Slot == From)
                return -1;
            if (Now[Slot].IsZero())
                return Slot;
            auto Occupant = DefinitionOf(Controller, Now[Slot]);
            if (TypeOf(Occupant) != Type)
                return Slot;
            if (RarityTarget < 0 && Rarity(Definition) > Rarity(Occupant) && SameItemKind(Definition, Occupant))
                RarityTarget = Slot;
        }
        bRaritySwap = RarityTarget >= 0;
        return RarityTarget;
    }

    void Update()
    {
        auto Player = (uint8_t*)LocalPlayer();
        auto Controller = Player ? *(uint8_t**)(Player + LocalPlayerController) : nullptr;
        if (!Controller || !AthenaControllerClass || !IsA((UObj*)Controller, AthenaControllerClass))
            return;
        auto QuickBars = *(uint8_t**)(Controller + ControllerQuickBars);
        if (!QuickBars)
            return;
        auto Bar = QuickBars + QuickBarsPrimary;
        auto SlotArray = (FArray*)(Bar + QuickBarSlots);
        if (!SlotArray->Data || SlotArray->Num <= LastSlot || SlotArray->Num > 16)
            return;

        bool bFirstLook = (UObj*)Controller != KnownController;
        KnownController = (UObj*)Controller;

        FGuid Now[LastSlot + 1]{};
        for (int i = FirstSlot; i <= LastSlot; i++)
            Now[i] = FirstItem(SlotArray->Data + (size_t)i * SlotSize);

        bool bWasFull = true;
        for (int i = FirstSlot; i <= LastSlot; i++)
            bWasFull = bWasFull && !Known[i].IsZero();

        if (!bFirstLook && !bWasFull && Tellurium::CustomSettings::Settings.bPreferredSlots)
        {
            bool bMoved = false;
            for (int i = FirstSlot; i <= LastSlot; i++)
            {
                if (Now[i].IsZero())
                    continue;
                bool bNew = true;
                for (int k = FirstSlot; k <= LastSlot && bNew; k++)
                    bNew = !(Known[k] == Now[i]);
                if (!bNew)
                    continue;

                auto Definition = DefinitionOf(Controller, Now[i]);
                int Type = TypeOf(Definition);
                bool bRaritySwap = false;
                int Target = TargetSlot(Controller, Now, i, Definition, Type, bRaritySwap);
                if (Target < FirstSlot || Target > LastSlot)
                    continue;

                Swap(Bar, SlotArray->Data, i, Target);
                FGuid Moved = Now[i];
                Now[i] = Now[Target];
                Now[Target] = Moved;
                bMoved = true;
                wchar_t Name[128] = L"";
                if (Definition)
                    NameToString(Definition->Name, Name, 128);
                Log("[Slots] %ls (%s) went to slot %d, moved to loadout slot %d%s", Name, TypeNames[Type], i, Target,
                    bRaritySwap ? " (higher rarity swap)" : "");
            }
            if (bMoved)
                Refresh((UObj*)Controller);
        }
        memcpy(Known, Now, sizeof(Known));
    }
}

void Tellurium::PreferredSlots::Prepare()
{
    if (!AthenaControllerClass)
        AthenaControllerClass = FindClass(L"FortPlayerControllerAthena");
    if (!Tellurium::CustomSettings::Settings.bPreferredSlots)
        return;
    if (!WeaponDefinitionClass)
        WeaponDefinitionClass = FindClass(L"FortWeaponItemDefinition");
    if (!ForceUpdateFunc)
        ForceUpdateFunc = FindFunction(L"ClientForceUpdateQuickbar", L"FortPlayerController");
}

void Tellurium::PreferredSlots::Tick()
{
    bool bInMatch = Tellurium::Fov::InMatch();
    if (!bInMatch)
    {
        if (bWasInMatch)
            KnownController = nullptr;
        bWasInMatch = false;
        return;
    }
    bWasInMatch = true;
    ULONGLONG Now = GetTickCount64();
    if (Now < PausedUntil)
        return;
    __try { Update(); }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        PausedUntil = Now + 1000;
        KnownController = nullptr;
        static int Logged = 0;
        if (Logged++ < 3)
            Log("[Slots] the quickbar couldn't be read yet, trying again in a second");
    }
}
