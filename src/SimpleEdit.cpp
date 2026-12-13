#include "pch.h"
#include "SimpleEdit.h"
#include "CustomSettings.h"
#include <cmath>
#include <cstring>

using namespace Engine1241;

namespace
{
    constexpr uint32_t ControllerEditing = 0x1438, ControllerCamera = 0x2B0;
    constexpr int IsEditingIndex = 0x1958 / 8;
    constexpr uint64_t ConfirmEditRva = 0x22F4500, SetPreviewStateRva = 0x1BCA780;
    constexpr uint32_t BuildingPattern = 0x998, BuildingSupport = 0x9D8, BuildingFlags = 0x6A0;
    constexpr uint32_t ActorRoot = 0x130, ComponentRotation = 0x1C0, ComponentLocation = 0x1D0;
    constexpr uint32_t SupportClasses = 0x50, SupportTiles = 0x88;
    constexpr uint32_t PatternTiles = 0x110;
    constexpr uint8_t Present = 0, Removed = 1, Either = 2;
    constexpr int MaxTiles = 9;
    constexpr float Reach = 0.68f;

    enum EKind { KindWall, KindFloor, KindRoof, KindOther };

    struct FVec { float X, Y, Z; };
    struct FQuat { float X, Y, Z, W; };
    template <typename T> struct TArr { T* Data; int32_t Num, Max; };
    struct FEditModeState { UObj* EditClass; int32_t RotationIterations; bool bMirrored; bool bCurrentlyValid; uint8_t Pad[2]; };

    UObj* Pending = nullptr;
    EKind PendingKind = KindOther;
    ULONGLONG PendingSince = 0;
    UObj* CameraLocationFunc = nullptr;
    UObj* CameraRotationFunc = nullptr;
    int Logs = 0;

    template <typename T> T& Field(UObj* Object, uint32_t Offset) { return *(T*)((uint8_t*)Object + Offset); }

    float Get(const FVec& V, int Axis) { return Axis == 0 ? V.X : Axis == 1 ? V.Y : V.Z; }
    void Set(FVec& V, int Axis, float Value) { (Axis == 0 ? V.X : Axis == 1 ? V.Y : V.Z) = Value; }
    FVec Sub(const FVec& A, const FVec& B) { return { A.X - B.X, A.Y - B.Y, A.Z - B.Z }; }

    FVec Unrotate(const FQuat& Q, const FVec& V)
    {
        float CX = -Q.X, CY = -Q.Y, CZ = -Q.Z;
        float TX = 2.f * (CY * V.Z - CZ * V.Y), TY = 2.f * (CZ * V.X - CX * V.Z), TZ = 2.f * (CX * V.Y - CY * V.X);
        return { V.X + Q.W * TX + (CY * TZ - CZ * TY), V.Y + Q.W * TY + (CZ * TX - CX * TZ), V.Z + Q.W * TZ + (CX * TY - CY * TX) };
    }

    EKind KindOf(UObj* Building)
    {
        static UObj* Classes[3]{};
        static const wchar_t* Names[3] = { L"BuildingWall", L"BuildingFloor", L"BuildingRoof" };
        for (int i = 0; i < 3; i++)
        {
            if (!Classes[i])
                Classes[i] = FindClass(Names[i]);
            if (Classes[i] && IsA(Building, Classes[i]))
                return (EKind)i;
        }
        return KindOther;
    }

    TArr<uint8_t>* TilesOf(UObj* Pattern)
    {
        if (!Pattern)
            return nullptr;
        auto Tiles = &Field<TArr<uint8_t>>(Pattern, PatternTiles);
        return Tiles->Data && Tiles->Num > 0 && Tiles->Num <= MaxTiles ? Tiles : nullptr;
    }

    void ClassName(UObj* Object, wchar_t* Out, size_t Count)
    {
        if (Object)
            NameToString(Object->Name, Out, Count);
        else
            wcscpy_s(Out, Count, L"(none)");
    }

    struct FLayout
    {
        int Count = 0;
        FVec Tile[MaxTiles]{};
        int Normal = 0, AxisA = 1, AxisB = 2;
        float Spacing[3]{};
        int MirrorAxis = 1;
        bool bCanRotate = false;
    };

    int TileAt(const FLayout& L, const FVec& P)
    {
        int Best = -1;
        float BestDistance = 1e30f;
        for (int i = 0; i < L.Count; i++)
        {
            FVec D = Sub(L.Tile[i], P);
            float Distance = D.X * D.X + D.Y * D.Y + D.Z * D.Z;
            if (Distance < BestDistance)
                BestDistance = Distance, Best = i;
        }
        float Step = L.Spacing[L.AxisA] < L.Spacing[L.AxisB] ? L.Spacing[L.AxisA] : L.Spacing[L.AxisB];
        return BestDistance <= Step * Step / 9.f ? Best : -1;
    }

    FVec Placed(const FLayout& L, int I, int Rotations, bool bFlip)
    {
        FVec P = L.Tile[I];
        if (bFlip)
            Set(P, L.MirrorAxis, -Get(P, L.MirrorAxis));
        for (int r = 0; r < (Rotations & 3); r++)
            P = { -P.Y, P.X, P.Z };
        return P;
    }

    bool Arrange(const FLayout& L, const TArr<uint8_t>& Pattern, int Rotations, bool bFlip, uint8_t* Out)
    {
        if (Pattern.Num != L.Count)
            return false;
        bool Taken[MaxTiles]{};
        for (int i = 0; i < L.Count; i++)
        {
            int j = TileAt(L, Placed(L, i, Rotations, bFlip));
            if (j < 0 || Taken[j])
                return false;
            Taken[j] = true;
            Out[j] = Pattern.Data[i];
        }
        return true;
    }

    bool Matches(const uint8_t* Have, const uint8_t* Want, int Count)
    {
        for (int i = 0; i < Count; i++)
            if (Have[i] != Either && Have[i] != Want[i])
                return false;
        return true;
    }

    bool ReadLayout(UObj* Building, UObj* Support, FLayout& L, FVec& Origin, FQuat& Rotation)
    {
        auto Root = Field<UObj*>(Building, ActorRoot);
        auto& Tiles = Field<TArr<UObj*>>(Support, SupportTiles);
        if (!Root || !Tiles.Data || Tiles.Num < 4 || Tiles.Num > MaxTiles)
            return false;
        Rotation = Field<FQuat>(Root, ComponentRotation);
        Origin = Field<FVec>(Root, ComponentLocation);
        L.Count = Tiles.Num;
        FVec Middle{};
        for (int i = 0; i < L.Count; i++)
        {
            if (!Tiles.Data[i])
                return false;
            L.Tile[i] = Unrotate(Rotation, Sub(Field<FVec>(Tiles.Data[i], ComponentLocation), Origin));
            Middle.X += L.Tile[i].X / L.Count, Middle.Y += L.Tile[i].Y / L.Count, Middle.Z += L.Tile[i].Z / L.Count;
        }
        float Low[3] = { 1e30f, 1e30f, 1e30f }, High[3] = { -1e30f, -1e30f, -1e30f };
        for (int i = 0; i < L.Count; i++)
        {
            L.Tile[i] = Sub(L.Tile[i], Middle);
            for (int a = 0; a < 3; a++)
            {
                float V = Get(L.Tile[i], a);
                Low[a] = V < Low[a] ? V : Low[a];
                High[a] = V > High[a] ? V : High[a];
            }
        }
        FVec MiddleWorld = Unrotate(FQuat{ -Rotation.X, -Rotation.Y, -Rotation.Z, Rotation.W }, Middle);
        Origin = { Origin.X + MiddleWorld.X, Origin.Y + MiddleWorld.Y, Origin.Z + MiddleWorld.Z };
        float Extent[3] = { High[0] - Low[0], High[1] - Low[1], High[2] - Low[2] };
        L.Normal = Extent[0] <= Extent[1] && Extent[0] <= Extent[2] ? 0 : Extent[1] <= Extent[2] ? 1 : 2;
        L.AxisA = L.Normal == 0 ? 1 : 0;
        L.AxisB = L.Normal == 2 ? 1 : 2;
        for (int a = 0; a < 3; a++)
        {
            float Step = 1e30f;
            for (int i = 0; i < L.Count; i++)
                for (int j = 0; j < L.Count; j++)
                {
                    float D = fabsf(Get(L.Tile[i], a) - Get(L.Tile[j], a));
                    if (D > 1.f && D < Step)
                        Step = D;
                }
            L.Spacing[a] = Step < 1e29f ? Step : 0.f;
        }
        if (L.Spacing[L.AxisA] <= 0.f || L.Spacing[L.AxisB] <= 0.f)
            return false;
        L.bCanRotate = L.Normal == 2;
        L.MirrorAxis = L.Normal == 2 ? 1 : (L.AxisA == 2 ? L.AxisB : L.AxisA);
        return true;
    }

    bool Aim(uint8_t* Controller, const FLayout& L, const FVec& Origin, const FQuat& Rotation, bool* Selected)
    {
        auto Camera = *(UObj**)(Controller + ControllerCamera);
        if (!Camera || !CameraLocationFunc || !CameraRotationFunc)
            return false;
        struct { FVec ReturnValue; } Where{};
        struct { float Pitch, Yaw, Roll; } Facing{};
        ProcessEvent(Camera, CameraLocationFunc, &Where);
        ProcessEvent(Camera, CameraRotationFunc, &Facing);
        float Pitch = Facing.Pitch * 0.01745329f, Yaw = Facing.Yaw * 0.01745329f;
        FVec Forward{ cosf(Pitch) * cosf(Yaw), cosf(Pitch) * sinf(Yaw), sinf(Pitch) };
        FVec From = Unrotate(Rotation, Sub(Where.ReturnValue, Origin));
        FVec Dir = Unrotate(Rotation, Forward);

        float Along = Get(Dir, L.Normal);
        FVec Hit{};
        bool bHit = fabsf(Along) > 1e-4f;
        if (bHit)
        {
            float T = -Get(From, L.Normal) / Along;
            bHit = T > 0.f;
            Hit = { From.X + Dir.X * T, From.Y + Dir.Y * T, From.Z + Dir.Z * T };
        }
        int Count = 0;
        for (int i = 0; i < L.Count && bHit; i++)
        {
            float DA = fabsf(Get(Hit, L.AxisA) - Get(L.Tile[i], L.AxisA)) / L.Spacing[L.AxisA];
            float DB = fabsf(Get(Hit, L.AxisB) - Get(L.Tile[i], L.AxisB)) / L.Spacing[L.AxisB];
            Selected[i] = DA < Reach && DB < Reach;
            Count += Selected[i];
        }
        if (Count)
            return true;
        int Best = -1;
        float BestDistance = 1e30f;
        for (int i = 0; i < L.Count; i++)
        {
            FVec D = Sub(L.Tile[i], From);
            float T = D.X * Dir.X + D.Y * Dir.Y + D.Z * Dir.Z;
            FVec Off = { D.X - Dir.X * T, D.Y - Dir.Y * T, D.Z - Dir.Z * T };
            float Distance = Off.X * Off.X + Off.Y * Off.Y + Off.Z * Off.Z;
            if (T > 0.f && Distance < BestDistance)
                BestDistance = Distance, Best = i;
        }
        if (Best < 0)
            return false;
        Selected[Best] = true;
        return true;
    }

    void Finish(uint8_t* Controller, UObj* Building, EKind Kind)
    {
        auto Support = Field<UObj*>(Building, BuildingSupport);
        FLayout L;
        FVec Origin{};
        FQuat Rotation{};
        auto Current = TilesOf(Field<UObj*>(Building, BuildingPattern));
        auto& Classes = Field<TArr<UObj*>>(Support, SupportClasses);
        bool Selected[MaxTiles]{};
        const char* Why = nullptr;
        if (!ReadLayout(Building, Support, L, Origin, Rotation))
            Why = "couldn't read the edit tiles";
        else if (!Current || Current->Num != L.Count)
            Why = "the piece's own tiles don't match the edit tiles";
        else if (!Classes.Data || Classes.Num <= 0)
            Why = "no edit shapes for this piece";
        else if (!Aim(Controller, L, Origin, Rotation, Selected))
            Why = "couldn't tell where the crosshair is";

        FEditModeState State{};
        uint8_t Want[MaxTiles]{};
        int Picked = 0;
        if (!Why)
        {
            bool bAnyPresent = false;
            for (int i = 0; i < L.Count; i++)
                if (Selected[i] && Current->Data[i] != Removed)
                    bAnyPresent = true;
            for (int i = 0; i < L.Count; i++)
            {
                Want[i] = Current->Data[i] == Removed ? Removed : Present;
                if (Selected[i])
                    Want[i] = bAnyPresent ? Removed : Present, Picked |= 1 << i;
            }
            bool bMirrored = (Field<uint8_t>(Building, BuildingFlags) & 4) != 0;
            for (int Pass = 0; Pass < 2 * 4 && !State.EditClass; Pass++)
            {
                bool bFlip = Pass >= 4;
                int Rotations = Pass & 3;
                if (Rotations && !L.bCanRotate)
                    continue;
                for (int c = 0; c < Classes.Num && !State.EditClass; c++)
                {
                    auto Class = Classes.Data[c];
                    auto Default = Class ? *(UObj**)((uint8_t*)Class + ClassDefaultObject) : nullptr;
                    auto Tiles = Default ? TilesOf(Field<UObj*>(Default, BuildingPattern)) : nullptr;
                    uint8_t Have[MaxTiles];
                    if (Tiles && Arrange(L, *Tiles, Rotations, bFlip, Have) && Matches(Have, Want, L.Count))
                        State = { Class, Rotations, bFlip ? !bMirrored : bMirrored, true, {} };
                }
            }
            if (!State.EditClass)
                Why = "no edit shape has those tiles";
        }

        if (Logs < 30)
        {
            Logs++;
            static const char* Kinds[] = { "wall", "floor", "roof", "piece" };
            wchar_t Name[128];
            ClassName(State.EditClass, Name, 128);
            Log("[Edit] Simple Edit on a %s: %d tiles, aimed at tiles mask 0x%X -> %s%ls (turns %d, mirrored %d)",
                Kinds[Kind], L.Count, Picked, Why ? Why : "", Why ? L"" : Name, State.RotationIterations, State.bMirrored);
        }
        if (State.EditClass)
            At<void(__fastcall*)(UObj*, FEditModeState*)>(SetPreviewStateRva)(Support, &State);
        At<void(__fastcall*)(UObj*)>(ConfirmEditRva)((UObj*)Controller);
    }
}

bool Tellurium::SimpleEdit::Begin(UObj* Controller, UObj* Building)
{
    (void)Controller;
    if (!Tellurium::CustomSettings::Settings.bSimpleEdit || !Building)
        return false;
    EKind Kind = KindOf(Building);
    if (Kind == KindOther)
        return false;
    if (!CameraLocationFunc) CameraLocationFunc = FindFunction(L"GetCameraLocation", L"PlayerCameraManager");
    if (!CameraRotationFunc) CameraRotationFunc = FindFunction(L"GetCameraRotation", L"PlayerCameraManager");
    if (!CameraLocationFunc || !CameraRotationFunc)
        return false;
    Pending = Building;
    PendingKind = Kind;
    PendingSince = GetTickCount64();
    return true;
}

void Tellurium::SimpleEdit::Tick(uint8_t* Controller)
{
    if (!Pending)
        return;
    __try
    {
        if (GetTickCount64() - PendingSince > 1500)
        {
            Log("[Edit] Simple Edit: the edit mode didn't open in time");
            Pending = nullptr;
            return;
        }
        auto Building = *(UObj**)(Controller + ControllerEditing);
        if (Building != Pending)
            return;
        auto IsEditing = (bool(__fastcall*)(UObj*))((UObj*)Controller)->VTable[IsEditingIndex];
        auto Support = Field<UObj*>(Building, BuildingSupport);
        if (!IsEditing((UObj*)Controller) || !Support)
            return;
        auto& Tiles = Field<TArr<UObj*>>(Support, SupportTiles);
        if (!Tiles.Data || Tiles.Num < 4 || !Tiles.Data[Tiles.Num - 1])
            return;
        Pending = nullptr;
        Finish(Controller, Building, PendingKind);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        Pending = nullptr;
        static bool bLogged = false;
        if (!bLogged)
            bLogged = true, Log("[Edit] Simple Edit: couldn't read the edit");
    }
}
