#include "pch.h"
#include "SettingsTab.h"
#include "Engine1241.h"
#include "CustomSettings.h"
#include "Fov.h"
#include "Unreal.h"
#include "TabIcon.h"
#include <shlobj.h>
#include <cstdio>
#include <cmath>
#include <cwchar>
#include <cwctype>
#include <string>
#include <vector>

using namespace Engine1241;

namespace
{
    constexpr int OnInitializeIndex = 616 / 8;
    constexpr uint64_t OnInitializeRva = 0x4F70B80;
    constexpr uint64_t RegisterSettingRva = 0x4FB0560;
    constexpr uint64_t FindSettingByDevNameRva = 0x4F93490;
    constexpr uint64_t GetTransientPackageRva = 0x2DC47B0;

    constexpr uint64_t StaticConstructObjectRva = 0x2E1B370;
    constexpr uint64_t MakeTextRva = 0x2B314D0;
    constexpr uint64_t AssignTextRva = 0x774120;
    constexpr uint64_t InitializeRva = 0x4F30690;
    constexpr uint64_t AddSettingRva = 0x4F227F0;
    constexpr uint64_t SetGetterRva = 0x4F73EA0;
    constexpr uint64_t SetSetterRva = 0x4F73F40;
    constexpr uint64_t AddOptionRva = 0x4F22320;
    constexpr uint64_t SetBoolDefaultRva = 0x4F735B0;
    constexpr uint64_t SetDefaultStringRva = 0x4F736E0;
    constexpr uint32_t SettingDevName = 0x68;
    constexpr uint32_t SettingDisplayName = 0x78;
    constexpr uint32_t SettingDescription = 0x90;
    constexpr uint32_t SettingHasDescription = 0xC8;

    constexpr uint64_t StringArrayCtorRva = 0xAF75F0;
    constexpr uint64_t MakeDataSourceRva = 0x4D83170;
    constexpr uint64_t DataSourceVTableRva = 0x6C8F1D8;
    constexpr int DataSourceVTableSize = 6;

    constexpr int ShimFilterIndex = 0x9A;
    constexpr int ShimCheckIndex = 0x99;
    constexpr uint64_t ShimCheckRva = 0x4DB2160;
    constexpr uint64_t AddToFilterRva = 0x4F22870;
    constexpr uint32_t ShimRegistry = 0x318;
    constexpr uint32_t MenuTabList = 0x4A0;
    constexpr uint32_t MenuSwitcher = 0x4A8;
    constexpr uint32_t TabListPreregistered = 0x350;
    constexpr uint32_t TabInfoSize = 0xC8;
    constexpr uint32_t TabInfoLabel = 0x10;
    constexpr uint32_t TabInfoButtonType = 0xB0;
    constexpr uint32_t TabInfoCreatedContent = 0xC0;
    constexpr uint32_t LabelInfoSize = 0xA0;
    constexpr uint32_t LabelIcon = 0x18;
    constexpr uint32_t BrushSize = 0x88;
    constexpr uint32_t UserWidgetTree = 0x1A8;
    constexpr uint32_t TreeRoot = 0x28;
    constexpr uint32_t ActivatableIsActive = 0x288;
    constexpr uint32_t PanelSlots = 0x108;
    constexpr uint32_t SwitcherActiveIndex = 0x120;
    constexpr uint32_t SlotContent = 0x30;

    struct FTArray { void* Data; int32_t Num; int32_t Max; };
    struct FStringRange { FStr* Begin; FStr* End; };
    struct FSharedRef { void* Object; uint8_t* Controller; };

    enum ESetting { CustomFOV, FOV, Crosshair, Style, Size, Thickness, Gap, Outline, Color, BuildSens, EditSens, SimpleEdit, Diagonals, ForwardAngle, StrafeAngle, BackwardAngle, CustomResolution, ResolutionHeight, PerformanceMode,
        GRenderDistance, GTextureBlur, GMeshDetail, GCharacterDetail, GShadows, GEffects, GFoliage, GParticles,
        GFog, GVolumetricFog, GAmbientOcclusion, GBloom, GMotionBlur, GDepthOfField, GLensFlares, GReflections,
        DisablePreEdits, ResetOnRelease, ResolutionWidth,
        PreferredSlots, LoadoutSlot1, LoadoutSlot2, LoadoutSlot3, LoadoutSlot4, LoadoutSlot5,
        SettingCount };

    struct FColorPreset { const wchar_t* Name; float R, G, B; };
    const FColorPreset ColorPresets[] = {
        { L"White", 1.f, 1.f, 1.f },
        { L"Cyan", 0.f, 1.f, 0.9f },
        { L"Green", 0.2f, 1.f, 0.2f },
        { L"Yellow", 1.f, 1.f, 0.f },
        { L"Red", 1.f, 0.2f, 0.2f },
        { L"Pink", 1.f, 0.4f, 0.8f },
        { L"Purple", 0.7f, 0.4f, 1.f },
    };
    constexpr int ColorPresetCount = sizeof(ColorPresets) / sizeof(ColorPresets[0]);

    constexpr float MinResolutionHeight = 600.f, MaxResolutionHeight = 2160.f;
    constexpr float MinResolutionWidth = 640.f, MaxResolutionWidth = 3840.f;
    constexpr int MaxFormattedNumber = 4095;

    float Snap(float Value, float Min, float Max, float Step)
    {
        Value = Value < Min ? Min : Value > Max ? Max : Value;
        return Min + roundf((Value - Min) / Step) * Step;
    }

    int NearestColor()
    {
        auto& C = Tellurium::CustomSettings::Settings.CrosshairColor;
        int Best = 0;
        float BestDistance = 1e9f;
        for (int i = 0; i < ColorPresetCount; i++)
        {
            float D = fabsf(C[0] - ColorPresets[i].R) + fabsf(C[1] - ColorPresets[i].G) + fabsf(C[2] - ColorPresets[i].B);
            if (D < BestDistance)
                BestDistance = D, Best = i;
        }
        return Best;
    }

    bool* BoolFor(int Id)
    {
        auto& S = Tellurium::CustomSettings::Settings;
        switch (Id)
        {
        case CustomFOV: return &S.bCustomFOV;
        case Crosshair: return &S.bCrosshair;
        case Outline: return &S.bCrosshairOutline;
        case CustomResolution: return &S.bCustomResolution;
        case PerformanceMode: return &S.bPerformanceMode;
        case Diagonals: return &S.bUseCustomDiagonals;
        case SimpleEdit: return &S.bSimpleEdit;
        case DisablePreEdits: return &S.bDisablePreEdits;
        case ResetOnRelease: return &S.bResetOnRelease;
        case PreferredSlots: return &S.bPreferredSlots;
        case GFog: return &S.bFog;
        case GVolumetricFog: return &S.bVolumetricFog;
        case GAmbientOcclusion: return &S.bAmbientOcclusion;
        case GBloom: return &S.bBloom;
        case GMotionBlur: return &S.bMotionBlur;
        case GDepthOfField: return &S.bDepthOfField;
        case GLensFlares: return &S.bLensFlares;
        case GReflections: return &S.bReflections;
        }
        return nullptr;
    }

    bool IsBool(int Id) { return BoolFor(Id) != nullptr; }
    bool IsGraphics(int Id) { return (Id >= GRenderDistance && Id <= GReflections); }

    void ValueString(int Id, wchar_t (&Out)[32])
    {
        auto& S = Tellurium::CustomSettings::Settings;
        if (IsBool(Id))
        {
            wcscpy_s(Out, *BoolFor(Id) ? L"true" : L"false");
            return;
        }
        float Value = 0;
        switch (Id)
        {
        case FOV: Value = Snap(S.FOV, 60, 120, 1); break;
        case BuildSens: Value = Snap(S.BuildSensitivity, 10, 500, 5); break;
        case EditSens: Value = Snap(S.EditSensitivity, 10, 500, 5); break;
        case ForwardAngle: Value = Snap((float)S.ForwardDiagonalAngle, 0, 90, 1); break;
        case StrafeAngle: Value = (float)S.StrafeAngle; break;
        case BackwardAngle: Value = (float)S.BackwardDiagonalAngle; break;
        case ResolutionHeight: Value = Snap((float)S.ResolutionHeight, MinResolutionHeight, MaxResolutionHeight, 10); break;
        case ResolutionWidth: Value = Snap((float)S.ResolutionWidth, MinResolutionWidth, MaxResolutionWidth, 10); break;
        case Style: Value = (float)S.CrosshairStyle; break;
        case Size: Value = Snap(S.CrosshairSize, 2, 30, 2); break;
        case Thickness: Value = Snap(S.CrosshairThickness, 1, 6, 1); break;
        case Gap: Value = Snap(S.CrosshairGap, 0, 12, 1); break;
        case Color: Value = (float)NearestColor(); break;
        case GRenderDistance: Value = Snap((float)S.RenderDistance, 10, 200, 5); break;
        case GTextureBlur: Value = Snap((float)S.TextureBlur, 0, 15, 1); break;
        case GMeshDetail: Value = Snap((float)S.MeshDetail, 10, 1000, 10); break;
        case GCharacterDetail: Value = Snap((float)S.CharacterDetail, 0, 4, 1); break;
        case GShadows: Value = Snap((float)S.ShadowQuality, 0, 6, 1); break;
        case GEffects: Value = Snap((float)S.EffectsQuality, 0, 4, 1); break;
        case GFoliage: Value = Snap((float)S.FoliageDensity, 0, 100, 5); break;
        case GParticles: Value = Snap((float)S.ParticleRate, 0, 100, 5); break;
        case LoadoutSlot1: case LoadoutSlot2: case LoadoutSlot3: case LoadoutSlot4: case LoadoutSlot5:
            Value = Snap((float)S.LoadoutSlot[Id - LoadoutSlot1], 0, 8, 1); break;
        }
        swprintf_s(Out, L"%f", (double)Value);
    }

    volatile ULONGLONG SaveAfter = 0;
    volatile ULONGLONG ResolutionAfter = 0;
    volatile long GraphicsVersion = 1;
    volatile bool bDiagonalsChanged = false;

    DWORD WINAPI SaveThread(LPVOID)
    {
        while (true)
        {
            Sleep(250);
            ULONGLONG Due = SaveAfter;
            if (Due && GetTickCount64() >= Due)
            {
                SaveAfter = 0;
                Tellurium::CustomSettings::Save();
            }
        }
        return 0;
    }

    void SetValueFromString(int Id, const wchar_t* Text)
    {
        auto& S = Tellurium::CustomSettings::Settings;
        wchar_t Before[32];
        ValueString(Id, Before);
        bool b = Text && (Text[0] == L't' || Text[0] == L'T');
        float Value = Text ? (float)_wtof(Text) : 0.f;
        if (auto Bool = BoolFor(Id))
            *Bool = b;
        switch (Id)
        {
        case FOV: S.FOV = Snap(Value, 60, 120, 1); break;
        case BuildSens: S.BuildSensitivity = Snap(Value, 10, 500, 5); break;
        case EditSens: S.EditSensitivity = Snap(Value, 10, 500, 5); break;
        case ForwardAngle: S.ForwardDiagonalAngle = (int)Snap(Value, 0, 90, 1); break;
        case StrafeAngle: S.StrafeAngle = (int)Snap(Value, 0, 180, 1); break;
        case BackwardAngle: S.BackwardDiagonalAngle = (int)Snap(Value, 90, 180, 1); break;
        case ResolutionHeight: S.ResolutionHeight = (int)Snap(Value, MinResolutionHeight, MaxResolutionHeight, 10); break;
        case ResolutionWidth: S.ResolutionWidth = (int)Snap(Value, MinResolutionWidth, MaxResolutionWidth, 10); break;
        case Style: S.CrosshairStyle = (int)Snap(Value, 0, 3, 1); break;
        case Size: S.CrosshairSize = Snap(Value, 2, 30, 2); break;
        case Thickness: S.CrosshairThickness = Snap(Value, 1, 6, 1); break;
        case Gap: S.CrosshairGap = Snap(Value, 0, 12, 1); break;
        case Color:
        {
            auto& P = ColorPresets[(int)Snap(Value, 0, ColorPresetCount - 1, 1)];
            S.CrosshairColor[0] = P.R, S.CrosshairColor[1] = P.G, S.CrosshairColor[2] = P.B;
            break;
        }
        case GRenderDistance: S.RenderDistance = (int)Snap(Value, 10, 200, 5); break;
        case GTextureBlur: S.TextureBlur = (int)Snap(Value, 0, 15, 1); break;
        case GMeshDetail: S.MeshDetail = (int)Snap(Value, 10, 1000, 10); break;
        case GCharacterDetail: S.CharacterDetail = (int)Snap(Value, 0, 4, 1); break;
        case GShadows: S.ShadowQuality = (int)Snap(Value, 0, 6, 1); break;
        case GEffects: S.EffectsQuality = (int)Snap(Value, 0, 4, 1); break;
        case GFoliage: S.FoliageDensity = (int)Snap(Value, 0, 100, 5); break;
        case GParticles: S.ParticleRate = (int)Snap(Value, 0, 100, 5); break;
        case LoadoutSlot1: case LoadoutSlot2: case LoadoutSlot3: case LoadoutSlot4: case LoadoutSlot5:
            S.LoadoutSlot[Id - LoadoutSlot1] = (int)Snap(Value, 0, 8, 1); break;
        }
        wchar_t After[32];
        ValueString(Id, After);
        if (wcscmp(Before, After) == 0)
            return;
        InterlockedIncrement(&Tellurium::CustomSettings::SettingsVersion);
        SaveAfter = GetTickCount64() + 600;
        if (Id == CustomResolution || Id == ResolutionHeight || Id == ResolutionWidth || Id == PerformanceMode)
            ResolutionAfter = GetTickCount64() + 500;
        if (IsGraphics(Id))
            InterlockedIncrement(&GraphicsVersion);
        if (Id == Diagonals)
            bDiagonalsChanged = true;
    }

    void* DataSourceVTables[SettingCount][DataSourceVTableSize]{};

    bool __fastcall DataSourceResolve(void*, void*) { return true; }

    template <int Id>
    FStr* __fastcall DataSourceGet(void*, FStr* Out, void*)
    {
        wchar_t Text[32];
        ValueString(Id, Text);
        *Out = MakeString(Text);
        return Out;
    }

    template <int Id>
    void __fastcall DataSourceSet(void*, void*, FStr* Value)
    {
        SetValueFromString(Id, Value ? Value->Data : nullptr);
    }

    template <int Id>
    void FillVTable()
    {
        auto Original = At<void**>(DataSourceVTableRva);
        for (int i = 0; i < DataSourceVTableSize; i++)
            DataSourceVTables[Id][i] = Original[i];
        DataSourceVTables[Id][2] = (void*)&DataSourceResolve;
        DataSourceVTables[Id][3] = (void*)&DataSourceGet<Id>;
        DataSourceVTables[Id][4] = (void*)&DataSourceSet<Id>;
    }

    void FillVTables()
    {
        FillVTable<CustomFOV>(); FillVTable<FOV>(); FillVTable<Crosshair>(); FillVTable<Style>(); FillVTable<Size>();
        FillVTable<Thickness>(); FillVTable<Gap>(); FillVTable<Outline>(); FillVTable<Color>();
        FillVTable<BuildSens>(); FillVTable<EditSens>(); FillVTable<SimpleEdit>(); FillVTable<Diagonals>();
        FillVTable<ForwardAngle>(); FillVTable<StrafeAngle>(); FillVTable<BackwardAngle>();
        FillVTable<CustomResolution>(); FillVTable<ResolutionHeight>(); FillVTable<PerformanceMode>();
        FillVTable<GRenderDistance>(); FillVTable<GTextureBlur>(); FillVTable<GMeshDetail>(); FillVTable<GCharacterDetail>();
        FillVTable<GShadows>(); FillVTable<GEffects>(); FillVTable<GFoliage>(); FillVTable<GParticles>();
        FillVTable<GFog>(); FillVTable<GVolumetricFog>(); FillVTable<GAmbientOcclusion>(); FillVTable<GBloom>();
        FillVTable<GMotionBlur>(); FillVTable<GDepthOfField>(); FillVTable<GLensFlares>(); FillVTable<GReflections>();
        FillVTable<DisablePreEdits>(); FillVTable<ResetOnRelease>(); FillVTable<ResolutionWidth>();
        FillVTable<PreferredSlots>(); FillVTable<LoadoutSlot1>(); FillVTable<LoadoutSlot2>(); FillVTable<LoadoutSlot3>();
        FillVTable<LoadoutSlot4>(); FillVTable<LoadoutSlot5>();
    }

    FSharedRef MakeDataSource(int Id)
    {
        FStr Segment = MakeString(L"Shatter");
        FStringRange Range{ &Segment, &Segment + 1 };
        FTArray Array{};
        At<void*(*)(FTArray*, FStringRange*)>(StringArrayCtorRva)(&Array, &Range);
        auto Controller = At<uint8_t*(*)(FTArray*)>(MakeDataSourceRva)(&Array);
        for (int32_t i = 0; i < Array.Num; i++)
            if (((FStr*)Array.Data)[i].Data)
                Tellurium::Unreal::FMemory::Free(((FStr*)Array.Data)[i].Data);
        if (Array.Data)
            Tellurium::Unreal::FMemory::Free(Array.Data);
        if (Segment.Data)
            Tellurium::Unreal::FMemory::Free(Segment.Data);
        if (!Controller)
            return {};

        auto Object = Controller + 16;
        if (!*(void**)(Object + 8))
        {
            *(void**)(Object + 8) = Object;
            *(void**)(Object + 16) = Controller;
            InterlockedIncrement((volatile long*)(Controller + 12));
        }
        *(void***)Object = DataSourceVTables[Id];
        return { Object, Controller };
    }

    UObj* CollectionClass = nullptr;
    UObj* BoolClass = nullptr;
    UObj* NumberClass = nullptr;
    UObj* RegistryClass = nullptr;
    UObj* OptionsMenuClass = nullptr;
    UObj* ShimClass = nullptr;
    UObj* CreateWidgetFunc = nullptr;
    UObj* WidgetLibrary = nullptr;
    UObj* AddChildFunc = nullptr;
    UObj* HasChildFunc = nullptr;
    UObj* RegisterFortTabFunc = nullptr;
    UObj* GetTabButtonFunc = nullptr;
    UObj* ScalarClass = nullptr;
    UObj* TextBlockClass = nullptr;
    UObj* GetTextFunc = nullptr;
    UObj* SetTextFunc = nullptr;
    UObj* TextToStringFunc = nullptr;
    UObj* TextLibraryDefault = nullptr;
    UObj* SetBrushFunc = nullptr;
    UObj* ImageSetBrushFunc = nullptr;
    UObj* BorderClass = nullptr;
    UObj* ImageClass = nullptr;
    UObj* PanelClass = nullptr;
    UObj* UserWidgetClass = nullptr;
    volatile bool bClassesReady = false;
    SRWLOCK ClassLock = SRWLOCK_INIT;

    bool EnsureClasses()
    {
        if (bClassesReady)
            return true;
        AcquireSRWLockExclusive(&ClassLock);
        if (!bClassesReady)
        {
            if (!CollectionClass) CollectionClass = FindClass(L"FortSettingCollection");
            if (!BoolClass) BoolClass = FindClass(L"FortSettingValueDiscreteDynamic_Bool");
            if (!NumberClass) NumberClass = FindClass(L"FortSettingValueDiscreteDynamic_Number");
            if (!RegistryClass) RegistryClass = FindClass(L"FortGameSettingRegistry");
            if (!OptionsMenuClass) OptionsMenuClass = FindClass(L"FortOptionsMenu");
            if (!ShimClass) ShimClass = FindClass(L"FortOptionsTab_NewSystemShim");
            if (!CreateWidgetFunc) CreateWidgetFunc = FindFunction(L"Create", L"WidgetBlueprintLibrary");
            if (!WidgetLibrary) WidgetLibrary = FindObject(L"Default__WidgetBlueprintLibrary");
            if (!AddChildFunc) AddChildFunc = FindFunction(L"AddChild", L"PanelWidget");
            if (!HasChildFunc) HasChildFunc = FindFunction(L"HasChild", L"PanelWidget");
            if (!RegisterFortTabFunc) RegisterFortTabFunc = FindFunction(L"RegisterFortTab", L"FortTabListWidgetBase");
            if (!GetTabButtonFunc) GetTabButtonFunc = FindFunction(L"GetTabButtonByID", L"CommonTabListWidget");
            if (!ScalarClass) ScalarClass = FindClass(L"FortSettingValueScalarDynamic");
            if (!TextBlockClass) TextBlockClass = FindClass(L"TextBlock");
            if (!GetTextFunc) GetTextFunc = FindFunction(L"GetText", L"TextBlock");
            if (!SetTextFunc) SetTextFunc = FindFunction(L"SetText", L"TextBlock");
            if (!TextToStringFunc) TextToStringFunc = FindFunction(L"Conv_TextToString", L"KismetTextLibrary");
            if (!TextLibraryDefault) TextLibraryDefault = FindObject(L"Default__KismetTextLibrary");
            if (!SetBrushFunc) SetBrushFunc = FindFunction(L"SetBrush", L"Border");
            if (!ImageSetBrushFunc) ImageSetBrushFunc = FindFunction(L"SetBrush", L"Image");
            if (!BorderClass) BorderClass = FindClass(L"Border");
            if (!ImageClass) ImageClass = FindClass(L"Image");
            if (!PanelClass) PanelClass = FindClass(L"PanelWidget");
            if (!UserWidgetClass) UserWidgetClass = FindClass(L"UserWidget");
            bClassesReady = CollectionClass && BoolClass && NumberClass && RegistryClass && OptionsMenuClass && ShimClass &&
                CreateWidgetFunc && WidgetLibrary && AddChildFunc && HasChildFunc &&
                RegisterFortTabFunc && GetTabButtonFunc && FindEngineObjects();
            static int Tries = 0;
            if (bClassesReady)
                Log("[Settings] found the settings classes (12.41)");
            else if (++Tries == 60)
                Log("[Settings] still looking for: %s%s%s%s%s%s%s%s%s%s%s%s",
                    CollectionClass ? "" : "collection ", BoolClass ? "" : "bool ", NumberClass ? "" : "number ",
                    RegistryClass ? "" : "registry ", OptionsMenuClass ? "" : "menu ", ShimClass ? "" : "shim ",
                    CreateWidgetFunc ? "" : "create ", WidgetLibrary ? "" : "widgetlibrary ", AddChildFunc ? "" : "addchild ",
                    HasChildFunc ? "" : "haschild ", RegisterFortTabFunc ? "" : "registertab ", GetTabButtonFunc ? "" : "gettabbutton ");
        }
        ReleaseSRWLockExclusive(&ClassLock);
        return bClassesReady;
    }

    const char* volatile StepWhat = "";
    const wchar_t* volatile StepName = L"";
    void Mark(const char* What, const wchar_t* Name = L"") { StepWhat = What; StepName = Name ? Name : L""; }

    int LogCrash(EXCEPTION_POINTERS* E, const char* What)
    {
        auto Record = E->ExceptionRecord;
        auto Address = (uint64_t)Record->ExceptionAddress;
        HMODULE Module = nullptr;
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)Address, &Module);
        char Path[MAX_PATH] = "?";
        if (Module)
            GetModuleFileNameA(Module, Path, MAX_PATH);
        auto Slash = strrchr(Path, '\\');
        auto C = E->ContextRecord;
        Log("[Settings] %s crashed (0x%08X) at %s+0x%llX while %s %ls (address 0x%llX)", What, Record->ExceptionCode,
            Slash ? Slash + 1 : Path, Address - (uint64_t)Module, StepWhat, StepName,
            Record->NumberParameters > 1 ? (unsigned long long)Record->ExceptionInformation[1] : 0ull);
        Log("[Settings]   rcx=%llX rdx=%llX r8=%llX r9=%llX rax=%llX rbx=%llX", C->Rcx, C->Rdx, C->R8, C->R9, C->Rax, C->Rbx);
        return EXCEPTION_EXECUTE_HANDLER;
    }

    UObj* NewSetting(UObj* Class)
    {
        using StaticConstructObjectFn = UObj*(*)(UObj*, UObj*, FName, uint32_t, uint32_t, UObj*, bool, void*, bool);
        auto Outer = At<UObj*(*)()>(GetTransientPackageRva)();
        auto Object = At<StaticConstructObjectFn>(StaticConstructObjectRva)(Class, Outer, FName{}, 0, 0, nullptr, false, nullptr, false);
        if (Object)
            KeepAlive(Object);
        return Object;
    }

    FText Text(const wchar_t* Value, const wchar_t* Key)
    {
        FText Out{};
        At<void(*)(FText*, const wchar_t*, const wchar_t*, const wchar_t*)>(MakeTextRva)(&Out, Value, L"Shatter", Key);
        return Out;
    }

    void Name(UObj* Setting, const wchar_t* DevName, const wchar_t* DisplayName, const wchar_t* Description)
    {
        Mark("naming", DevName);
        auto& Dev = *(FStr*)((uint8_t*)Setting + SettingDevName);
        if (Dev.Data)
            Tellurium::Unreal::FMemory::Free(Dev.Data);
        Dev = MakeString(DevName);

        wchar_t Key[96];
        swprintf_s(Key, L"%s_Name", DevName);
        auto Display = Text(DisplayName, _wcsdup(Key));
        At<void(*)(void*, FText*)>(AssignTextRva)((uint8_t*)Setting + SettingDisplayName, &Display);
        if (Description)
        {
            swprintf_s(Key, L"%s_Description", DevName);
            auto Desc = Text(Description, _wcsdup(Key));
            At<void(*)(void*, FText*)>(AssignTextRva)((uint8_t*)Setting + SettingDescription, &Desc);
            *((uint8_t*)Setting + SettingHasDescription) = 1;
        }
    }

    void Bind(UObj* Setting, int Id)
    {
        Mark("making the data source", nullptr);
        auto Source = MakeDataSource(Id);
        if (!Source.Object)
            return;
        Mark("setting the getter and setter", nullptr);
        At<void(*)(UObj*, FSharedRef*)>(SetGetterRva)(Setting, &Source);
        At<void(*)(UObj*, FSharedRef*)>(SetSetterRva)(Setting, &Source);
    }

    UObj* NewCollection(const wchar_t* DevName, const wchar_t* DisplayName)
    {
        Mark("creating collection", DevName);
        auto Collection = NewSetting(CollectionClass);
        if (Collection)
            Name(Collection, DevName, DisplayName, nullptr);
        return Collection;
    }

    void AddBool(UObj* Parent, int Id, const wchar_t* DevName, const wchar_t* DisplayName, const wchar_t* Description, bool bDefault)
    {
        Mark("creating bool", DevName);
        auto Setting = NewSetting(BoolClass);
        if (!Setting)
            return;
        Name(Setting, DevName, DisplayName, Description);
        Bind(Setting, Id);
        Mark("setting the default of", DevName);
        At<void(*)(UObj*, bool)>(SetBoolDefaultRva)(Setting, bDefault);
        Mark("adding and initializing", DevName);
        At<void(*)(UObj*, UObj*)>(AddSettingRva)(Parent, Setting);
    }

    void AddNumber(UObj* Parent, int Id, const wchar_t* DevName, const wchar_t* DisplayName, const wchar_t* Description,
        float Min, float Max, float Step, float Default, const wchar_t* const* Labels = nullptr)
    {
        Mark("creating number", DevName);
        auto Setting = NewSetting(NumberClass);
        if (!Setting)
            return;
        Name(Setting, DevName, DisplayName, Description);
        Bind(Setting, Id);
        Mark("adding the options of", DevName);
        int Count = (int)roundf((Max - Min) / Step) + 1;
        for (int Index = 0; Index < Count; Index++)
        {
            float Value = Min + Index * Step;
            wchar_t Label[32], Key[96], ValueText[32];
            if (Labels)
                wcscpy_s(Label, Labels[Index]);
            else
                swprintf_s(Label, L"%g", Value);
            swprintf_s(Key, L"%s_Option%d", DevName, Index);
            swprintf_s(ValueText, L"%f", (double)Value);
            auto OptionValue = MakeString(ValueText);
            auto OptionText = Text(_wcsdup(Label), _wcsdup(Key));
            At<void(*)(UObj*, FStr*, FText*)>(AddOptionRva)(Setting, &OptionValue, &OptionText);
        }
        Mark("setting the default of", DevName);
        wchar_t DefaultText[32];
        swprintf_s(DefaultText, L"%f", (double)Default);
        auto DefaultValue = MakeString(DefaultText);
        At<void(*)(UObj*, FStr*)>(SetDefaultStringRva)(Setting, &DefaultValue);
        Mark("adding and initializing", DevName);
        At<void(*)(UObj*, UObj*)>(AddSettingRva)(Parent, Setting);
    }

    constexpr uint32_t ScalarGetter = 0x110, ScalarSetter = 0x120;
    constexpr uint32_t ScalarDefault = 0x130;
    constexpr uint32_t ScalarRange = 0x148;
    constexpr uint32_t ScalarStep = 0x168;
    constexpr uint64_t SetDisplayFormatRva = 0x4F73DA0;
    constexpr uint64_t SourceAsIntegerRva = 0x7C25470;

    FText NumberTexts[MaxFormattedNumber + 1]{};

    FText* NumberText(int Value)
    {
        auto& Cached = NumberTexts[Value];
        if (!Cached.Data)
        {
            wchar_t Label[8], Key[32];
            swprintf_s(Label, L"%d", Value);
            swprintf_s(Key, L"ShatterNumber%d", Value);
            Cached = Text(_wcsdup(Label), _wcsdup(Key));
        }
        return &Cached;
    }

    void MakeNumberTexts()
    {
        for (int i = 0; i <= 200; i++)
            NumberText(i);
    }

    FText* __fastcall FormatWholeNumber(FText* Out, void*, double* Source, double*)
    {
        int Value = (int)lround(Source ? *Source : 0.0);
        Value = Value < 0 ? 0 : Value > MaxFormattedNumber ? MaxFormattedNumber : Value;
        *Out = *NumberText(Value);
        if (Out->Controller)
            InterlockedIncrement((volatile long*)((uint8_t*)Out->Controller + 8));
        return Out;
    }

    FText OneDecimalTexts[181]{};

    FText* OneDecimalText(int Value)
    {
        int Index = Value < 0 ? 0 : Value > 180 ? 180 : Value;
        auto& Cached = OneDecimalTexts[Index];
        if (!Cached.Data)
        {
            wchar_t Label[8], Key[32];
            swprintf_s(Label, L"%d.0", Index);
            swprintf_s(Key, L"ShatterDecimal%d", Index);
            Cached = Text(_wcsdup(Label), _wcsdup(Key));
        }
        return &Cached;
    }

    FText* __fastcall FormatOneDecimal(FText* Out, void*, double* Source, double*)
    {
        int Value = (int)lround(Source ? *Source : 0.0);
        *Out = *OneDecimalText(Value);
        if (Out->Controller)
            InterlockedIncrement((volatile long*)((uint8_t*)Out->Controller + 8));
        return Out;
    }

    UObj* AddScalar(UObj* Parent, int Id, const wchar_t* DevName, const wchar_t* DisplayName, const wchar_t* Description,
        double Min, double Max, double Step, double Default, int Format = 0)
    {
        if (!ScalarClass)
            return nullptr;
        MakeNumberTexts();
        Mark("creating slider", DevName);
        auto Setting = NewSetting(ScalarClass);
        if (!Setting)
            return nullptr;
        auto S = (uint8_t*)Setting;
        Name(Setting, DevName, DisplayName, Description);
        Mark("making the data source", DevName);
        auto Source = MakeDataSource(Id);
        if (!Source.Object)
            return nullptr;
        for (uint32_t Offset : { ScalarGetter, ScalarSetter })
        {
            *(void**)(S + Offset) = Source.Object;
            *(void**)(S + Offset + 8) = Source.Controller;
            InterlockedIncrement((volatile long*)(Source.Controller + 8));
        }
        *(double*)(S + ScalarDefault) = Default;
        *(S + ScalarDefault + 8) = 1;
        *(S + ScalarRange) = 1;
        *(double*)(S + ScalarRange + 8) = Min;
        *(S + ScalarRange + 0x10) = 1;
        *(double*)(S + ScalarRange + 0x18) = Max;
        *(double*)(S + ScalarStep) = Step;
        Mark("setting the format of", DevName);
        alignas(16) uint8_t FormatData[0x40];
        memcpy(FormatData, At<void*>(SourceAsIntegerRva), sizeof(FormatData));
        if (Format == 2)
            *(void**)FormatData = (void*)&FormatOneDecimal;
        else if (Format != 1)
            *(void**)FormatData = (void*)&FormatWholeNumber;
        At<void(*)(UObj*, void*)>(SetDisplayFormatRva)(Setting, FormatData);
        Mark("adding and initializing", DevName);
        At<void(*)(UObj*, UObj*)>(AddSettingRva)(Parent, Setting);
        return Setting;
    }

    UObj* FindShatterCollection(UObj* Registry)
    {
        auto Dev = MakeString(L"ShatterCollection");
        auto Found = At<UObj*(*)(UObj*, FStr*)>(FindSettingByDevNameRva)(Registry, &Dev);
        if (Dev.Data)
            Tellurium::Unreal::FMemory::Free(Dev.Data);
        return Found;
    }

    void BuildCollection(UObj* Registry, UObj* LocalPlayer)
    {
        Mark("looking for", L"ShatterCollection");
        if (!EnsureClasses() || FindShatterCollection(Registry))
            return;

        auto Top = NewCollection(L"ShatterCollection", L"Shatter");
        if (!Top)
            return;
        Mark("initializing", L"ShatterCollection");
        At<void(*)(UObj*, UObj*)>(InitializeRva)(Top, LocalPlayer);

        auto Camera = NewCollection(L"ShatterCameraCollection", L"Camera");
        At<void(*)(UObj*, UObj*)>(AddSettingRva)(Top, Camera);
        AddBool(Camera, CustomFOV, L"ShatterCustomFOV", L"Custom FOV",
            L"Use a custom field of view instead of the default one. Aiming down sights still zooms in as normal.", false);
        const wchar_t* FovDescription = L"Adjusts how wide your view is while Custom FOV is on. Higher values show more of the world around you.";
        if (!AddScalar(Camera, FOV, L"ShatterFOV", L"Field of View", FovDescription, 60, 120, 1, 90))
            AddNumber(Camera, FOV, L"ShatterFOV", L"Field of View", FovDescription, 60, 120, 5, 90);

        auto Screen = NewCollection(L"ShatterResolutionCollection", L"Resolution");
        At<void(*)(UObj*, UObj*)>(AddSettingRva)(Top, Screen);
        AddBool(Screen, CustomResolution, L"ShatterCustomResolution", L"Custom Resolution",
            L"Renders the game at the resolution below and stretches it to fill your screen (for example 1440x1080 stretched). Your monitor's resolution is not changed.",
            false);
        const wchar_t* WidthDescription = L"Horizontal resolution used by Custom Resolution. Values lower than your screen's width stretch the image wider.";
        if (!AddScalar(Screen, ResolutionWidth, L"ShatterResolutionWidth", L"Width", WidthDescription, 640, 3840, 10, 1440))
            Log("[Settings] no slider for the resolution width");
        const wchar_t* HeightDescription = L"Vertical resolution used by Custom Resolution. Lower values may improve performance.";
        if (!AddScalar(Screen, ResolutionHeight, L"ShatterResolutionHeight", L"Height", HeightDescription, 600, 2160, 10, 1080))
            Log("[Settings] no slider for the resolution height");

        auto Detail = NewCollection(L"ShatterGraphicsDetail", L"View Distance & Detail");
        At<void(*)(UObj*, UObj*)>(AddSettingRva)(Top, Detail);
        if (!AddScalar(Detail, GRenderDistance, L"ShatterRenderDistance", L"Render Distance",
            L"Adjusts the distance at which objects are visible. Lower values may improve performance.", 10, 200, 5, 100, 1))
            AddNumber(Detail, GRenderDistance, L"ShatterRenderDistance", L"Render Distance", nullptr, 10, 200, 10, 100);
        if (!AddScalar(Detail, GMeshDetail, L"ShatterMeshDetail", L"Mesh Simplify Distance",
            L"Adjusts how soon structures, trees and props switch to lower detail models. Higher values may improve performance.", 10, 1000, 10, 100, 1))
            AddNumber(Detail, GMeshDetail, L"ShatterMeshDetail", L"Mesh Simplify Distance", nullptr, 10, 1000, 90, 100);
        static const wchar_t* CharacterLevels[] = { L"Full", L"Lower", L"Low", L"Lowest", L"Potato" };
        AddNumber(Detail, GCharacterDetail, L"ShatterCharacterDetail", L"Character Detail",
            L"Adjusts the detail of player and character models. Lower detail may improve performance.", 0, 4, 1, 0, CharacterLevels);
        if (!AddScalar(Detail, GTextureBlur, L"ShatterTextureBlur", L"Texture Blur (Potato)",
            L"Lowers the resolution of textures across the island. Higher values use less video memory and may improve performance.", 0, 15, 1, 0))
            AddNumber(Detail, GTextureBlur, L"ShatterTextureBlur", L"Texture Blur (Potato)", nullptr, 0, 15, 1, 0);
        if (!AddScalar(Detail, GFoliage, L"ShatterFoliage", L"Grass and Foliage",
            L"Adjusts how much grass and foliage is shown. Lower values may improve performance.", 0, 100, 5, 100, 1))
            AddNumber(Detail, GFoliage, L"ShatterFoliage", L"Grass and Foliage", nullptr, 0, 100, 25, 100);
        auto Lighting = NewCollection(L"ShatterGraphicsLighting", L"Shadows & Lighting");
        At<void(*)(UObj*, UObj*)>(AddSettingRva)(Top, Lighting);
        static const wchar_t* ShadowLevels[] = { L"Game", L"Off", L"128 px", L"256 px", L"512 px", L"1024 px", L"2048 px" };
        AddNumber(Lighting, GShadows, L"ShatterShadows", L"Shadows",
            L"Adjusts the quality of shadows. Game uses your Graphics Quality setting. Lower values may improve performance.", 0, 6, 1, 0, ShadowLevels);
        AddBool(Lighting, GAmbientOcclusion, L"ShatterAmbientOcclusion", L"Ambient Occlusion", L"Toggles soft shadows where objects meet. Turning this off may improve performance.", true);
        AddBool(Lighting, GVolumetricFog, L"ShatterVolumetricFog", L"Volumetric Fog", L"Toggles light shafts through fog. Turning this off may improve performance.", true);
        AddBool(Lighting, GFog, L"ShatterFog", L"Fog", L"Toggles the fog over the island. Turning this off may improve performance.", true);
        AddBool(Lighting, GReflections, L"ShatterReflections", L"Reflections", L"Toggles reflections on water and glass. Turning this off may improve performance.", true);
        auto Effects = NewCollection(L"ShatterGraphicsEffects", L"Effects & Post Processing");
        At<void(*)(UObj*, UObj*)>(AddSettingRva)(Top, Effects);
        static const wchar_t* EffectLevels[] = { L"Game", L"Low", L"Medium", L"High", L"Epic" };
        AddNumber(Effects, GEffects, L"ShatterEffects", L"Effects Quality",
            L"Adjusts the quality of visual effects such as explosions and the storm. Game uses your Graphics Quality setting. Lower values may improve performance.", 0, 4, 1, 0, EffectLevels);
        if (!AddScalar(Effects, GParticles, L"ShatterParticles", L"Particle Amount",
            L"Adjusts how many particles effects create. Lower values may improve performance.", 0, 100, 5, 100, 1))
            AddNumber(Effects, GParticles, L"ShatterParticles", L"Particle Amount", nullptr, 0, 100, 25, 100);
        AddBool(Effects, GBloom, L"ShatterBloom", L"Bloom", L"Toggles the glow around bright lights.", true);
        AddBool(Effects, GMotionBlur, L"ShatterMotionBlur", L"Motion Blur", L"Toggles motion blur.", true);
        AddBool(Effects, GDepthOfField, L"ShatterDepthOfField", L"Depth of Field", L"Toggles blurring of distant backgrounds.", true);
        AddBool(Effects, GLensFlares, L"ShatterLensFlares", L"Lens Flares", L"Toggles lens flares from bright light sources.", true);

        auto Building = NewCollection(L"ShatterBuildingCollection", L"Building");
        At<void(*)(UObj*, UObj*)>(AddSettingRva)(Top, Building);
        auto& Edits = Tellurium::CustomSettings::Settings;
        AddBool(Building, SimpleEdit, L"ShatterSimpleEdit", L"Simple Edit",
            L"Simplifies editing. In Building Mode, aim at a structure to preview the edit, then press Edit to apply it instantly.",
            Edits.bSimpleEdit);
        AddBool(Building, DisablePreEdits, L"ShatterDisablePreEdits", L"Disable Pre-Edits",
            L"Prevents editing the building preview while in Building Mode.",
            Edits.bDisablePreEdits);
        AddBool(Building, ResetOnRelease, L"ShatterResetOnRelease", L"Reset on Release",
            L"When enabled, building edits are reset when the Reset Building Edit key is released.",
            Edits.bResetOnRelease);

        auto Cross = NewCollection(L"ShatterCrosshairCollection", L"Crosshair");
        At<void(*)(UObj*, UObj*)>(AddSettingRva)(Top, Cross);
        AddBool(Cross, Crosshair, L"ShatterCrosshair", L"Custom Crosshair",
            L"Shows a custom crosshair in the center of the screen during matches.", false);
        static const wchar_t* Styles[] = { L"Cross", L"Dot", L"Circle", L"Cross and Dot" };
        AddNumber(Cross, Style, L"ShatterCrosshairStyle", L"Style", L"Adjusts the shape of the custom crosshair.", 0, 3, 1, 0, Styles);
        AddNumber(Cross, Size, L"ShatterCrosshairSize", L"Size", L"Adjusts the size of the custom crosshair.", 2, 30, 2, 8);
        AddNumber(Cross, Thickness, L"ShatterCrosshairThickness", L"Thickness", L"Adjusts the line thickness of the custom crosshair.", 1, 6, 1, 2);
        AddNumber(Cross, Gap, L"ShatterCrosshairGap", L"Gap", L"Adjusts the space between the center and the crosshair lines.", 0, 12, 1, 3);
        AddBool(Cross, Outline, L"ShatterCrosshairOutline", L"Outline", L"Adds a dark outline so the crosshair stays visible on bright backgrounds.", true);
        static const wchar_t* Colors[ColorPresetCount];
        for (int i = 0; i < ColorPresetCount; i++)
            Colors[i] = ColorPresets[i].Name;
        AddNumber(Cross, Color, L"ShatterCrosshairColor", L"Color", L"Adjusts the color of the custom crosshair.", 0, ColorPresetCount - 1, 1, 1, Colors);

        Mark("registering", L"ShatterCollection");
        At<void(*)(UObj*, UObj*)>(RegisterSettingRva)(Registry, Top);
        Log("[Settings] added the Shatter settings to a registry");
    }

    UObj* FrameRateSetting = nullptr;
    bool OptionValueAt(UObj* Setting, int Index, wchar_t (&Out)[24]);
    bool MatchesOption(const wchar_t* Option, double Number);
    int OptionCount(UObj* Setting);

    bool Has360Option(UObj* Setting)
    {
        int Num = OptionCount(Setting);
        for (int i = 0; i < Num && i < 64; i++)
        {
            wchar_t Value[24];
            if (OptionValueAt(Setting, i, Value) && MatchesOption(Value, 360.0))
                return true;
        }
        return false;
    }
    UObj* GameSettingsRegistry = nullptr;
    int32_t GameSettingsRegistryIndex = 0, GameSettingsRegistrySerial = 0;
    int GameSettingsScans = 0;
    ULONGLONG NextGameSettingsScan = 0;
    constexpr int MaxGameSettingsScans = 60;

    bool Readable(const void* Address, size_t Size)
    {
        if (!Address || !Size)
            return false;
        MEMORY_BASIC_INFORMATION Info{};
        if (VirtualQuery(Address, &Info, sizeof(Info)) != sizeof(Info))
            return false;
        if (Info.State != MEM_COMMIT || (Info.Protect & (PAGE_NOACCESS | PAGE_GUARD)))
            return false;
        auto Start = (uintptr_t)Address;
        auto End = (uintptr_t)Info.BaseAddress + Info.RegionSize;
        return Start <= End && Size <= End - Start;
    }

    bool InImage(const void* Address)
    {
        auto Value = (uintptr_t)Address;
        return Value >= (uintptr_t)Base && Value < (uintptr_t)Base + 0x20000000;
    }

    [[maybe_unused]] FTArray* FindOptionArray(UObj* Setting, size_t& Stride)
    {
        static const size_t Strides[] = { 0x28, 0x30, 0x20, 0x38 };
        for (size_t Try : Strides)
        {
            for (size_t Offset = 0; Offset + sizeof(FTArray) <= 0x300; Offset += 8)
            {
                if (!Readable((uint8_t*)Setting + Offset, sizeof(FTArray)))
                    break;
                auto Candidate = (FTArray*)((uint8_t*)Setting + Offset);
                int Num = Candidate->Num;
                if (!Candidate->Data || Num < 3 || Num > 64 || Candidate->Max < Num)
                    continue;
                if (!Readable(Candidate->Data, (size_t)Num * Try))
                    continue;
                bool bOk = true;
                for (int i = 0; i < Num && bOk; i++)
                {
                    auto Value = (FStr*)((uint8_t*)Candidate->Data + (size_t)i * Try);
                    if (!Value->Data || Value->Num < 1 || Value->Num > 20 || !Readable(Value->Data, (size_t)Value->Num * sizeof(wchar_t)))
                    {
                        bOk = false;
                        break;
                    }
                    wchar_t Copy[24] = L"";
                    wcsncpy_s(Copy, Value->Data, 24);
                    wchar_t* End = nullptr;
                    double Number = wcstod(Copy, &End);
                    if (!End || *End != 0 || Number < 0 || Number > 2000)
                    {
                        bOk = false;
                        break;
                    }
                }
                if (bOk)
                {
                    Stride = Try;
                    return Candidate;
                }
            }
        }
        return nullptr;
    }

    constexpr uint32_t OptionValuesOffset = 0x158;
    constexpr uint32_t OptionValueCountOffset = 0x160;
    constexpr uint32_t OptionTextsOffset = 0x168;
    constexpr uint32_t OptionTextCountOffset = 0x170;

    int CountAt(UObj* Setting, uint32_t Offset, int Limit)
    {
        if (!Readable((uint8_t*)Setting + Offset, sizeof(int)))
            return 0;
        int Num = *(int*)((uint8_t*)Setting + Offset);
        return Num > 0 && Num <= Limit ? Num : 0;
    }

    int OptionCount(UObj* Setting)
    {
        return CountAt(Setting, OptionValueCountOffset, 64);
    }

    bool OptionValueAt(UObj* Setting, int Index, wchar_t (&Out)[24])
    {
        Out[0] = 0;
        int Num = OptionCount(Setting);
        if (Index < 0 || Index >= Num || !Readable((uint8_t*)Setting + OptionValuesOffset, sizeof(void*)))
            return false;
        auto Values = (FStr*)*(void**)((uint8_t*)Setting + OptionValuesOffset);
        if (!Values || !Readable(&Values[Index], sizeof(FStr)))
            return false;
        auto& Value = Values[Index];
        if (!Value.Data || Value.Num < 1 || Value.Num > 24 || !Readable(Value.Data, (size_t)Value.Num * sizeof(wchar_t)))
            return false;
        wcsncpy_s(Out, Value.Data, 24);
        return true;
    }

    bool MoveLastOptionUp(UObj* Setting, const wchar_t* Expected)
    {
        int Num = OptionCount(Setting);
        if (Num < 3 || CountAt(Setting, OptionTextCountOffset, 64) != Num)
            return false;
        if (!Readable((uint8_t*)Setting + OptionValuesOffset, sizeof(void*)) ||
            !Readable((uint8_t*)Setting + OptionTextsOffset, sizeof(void*)))
            return false;
        auto Values = (FStr*)*(void**)((uint8_t*)Setting + OptionValuesOffset);
        auto Labels = (uint8_t*)*(void**)((uint8_t*)Setting + OptionTextsOffset);
        if (!Values || !Labels || !Readable(Values, (size_t)Num * sizeof(FStr)) || !Readable(Labels, (size_t)Num * 24))
            return false;
        auto& Last = Values[Num - 1];
        if (!Last.Data || !Readable(Last.Data, sizeof(wchar_t)) || wcscmp(Last.Data, Expected) != 0)
            return false;
        FStr ValueBuffer = Values[Num - 2];
        Values[Num - 2] = Values[Num - 1];
        Values[Num - 1] = ValueBuffer;
        uint8_t LabelBuffer[24];
        memcpy(LabelBuffer, Labels + (size_t)(Num - 2) * 24, 24);
        memcpy(Labels + (size_t)(Num - 2) * 24, Labels + (size_t)(Num - 1) * 24, 24);
        memcpy(Labels + (size_t)(Num - 1) * 24, LabelBuffer, 24);
        return true;
    }

    bool MatchesOption(const wchar_t* Option, double Number)
    {
        wchar_t Copy[24] = L"";
        wcsncpy_s(Copy, Option, 24);
        wchar_t* End = nullptr;
        double Parsed = wcstod(Copy, &End);
        if (!End || *End != 0)
            return false;
        double Difference = Parsed > Number ? Parsed - Number : Number - Parsed;
        return Difference <= 0.01;
    }

    bool ExtendNumberArray(UObj* Setting, double Value)
    {
        int Num = OptionCount(Setting);
        if (Num < 3 || !Readable((uint8_t*)Setting + OptionValuesOffset, sizeof(void*)))
            return false;
        auto Strings = (FStr*)*(void**)((uint8_t*)Setting + OptionValuesOffset);
        if (!Strings || !Readable(Strings, (size_t)Num * sizeof(FStr)))
            return false;
        const size_t Sizes[] = { 4, 8 };
        for (size_t Size : Sizes)
        {
            for (size_t Offset = 0x100; Offset + sizeof(FTArray) <= 0x2F0; Offset += 8)
            {
                if (!Readable((uint8_t*)Setting + Offset, sizeof(FTArray)))
                    break;
                auto Candidate = (FTArray*)((uint8_t*)Setting + Offset);
                if (!Candidate->Data || Candidate->Num != Num || Candidate->Max < Num || Candidate->Max > 64)
                    continue;
                if (Candidate->Max == Num || !Readable(Candidate->Data, (size_t)(Num + 1) * Size))
                    continue;
                auto Numbers = (uint8_t*)Candidate->Data;
                bool bOk = true;
                for (int i = 0; i < Num && bOk; i++)
                {
                    auto& Option = Strings[i];
                    if (!Option.Data || Option.Num < 1 || Option.Num > 24 || !Readable(Option.Data, (size_t)Option.Num * sizeof(wchar_t)))
                    {
                        bOk = false;
                        break;
                    }
                    double Stored = Size == 4 ? (double)*(float*)(Numbers + (size_t)i * Size) : *(double*)(Numbers + (size_t)i * Size);
                    bOk = MatchesOption(Option.Data, Stored);
                }
                if (!bOk)
                    continue;
                memmove(Numbers + (size_t)Num * Size, Numbers + (size_t)(Num - 1) * Size, Size);
                if (Size == 4)
                    *(float*)(Numbers + (size_t)(Num - 1) * Size) = (float)Value;
                else
                    *(double*)(Numbers + (size_t)(Num - 1) * Size) = Value;
                Candidate->Num = Num + 1;
                Log("[Settings] frame rate limit: the row keeps its numbers at +0x%llX (%d-byte), 360 went in there too",
                    (unsigned long long)Offset, (int)Size);
                return true;
            }
        }
        return false;
    }

    extern UObj* AllGameSettings[1024];
    extern int AllGameSettingCount;
    bool DevNameHas(UObj* Setting, const wchar_t* Needle);
    void AddGameOption(UObj* Setting, const wchar_t* Value, const wchar_t* Label, const wchar_t* Key);
    bool IsAlive(UObj* Object, int32_t Index, int32_t Serial);

    UObj* QualityRow = nullptr;
    int32_t QualityRowIndex = 0, QualityRowSerial = 0;
    int QualityRowAttempts = 0;
    bool bQualityRowAdded = false;
    bool bQualityRowRenamed = false;
    bool bQualityRowDumped = false;
    wchar_t QualityRowValue[32] = L"";
    wchar_t LastQualityRowValue[64] = L"";
    bool bQualityRowSeen = false;

    bool ReadRowValue(UObj* Setting, wchar_t (&Out)[64])
    {
        Out[0] = 0;
        int Num = OptionCount(Setting);
        int Total = Num < 32 ? Num : 32;
        if (Total < 1)
            return false;
        wchar_t Options[32][24];
        for (int i = 0; i < Total; i++)
            if (!OptionValueAt(Setting, i, Options[i]))
                return false;
        for (size_t Offset = 0x40; Offset + sizeof(FStr) <= 0x300; Offset += 8)
        {
            if (!Readable((uint8_t*)Setting + Offset, sizeof(FStr)))
                break;
            auto& Field = *(FStr*)((uint8_t*)Setting + Offset);
            if (!Field.Data || Field.Num < 1 || Field.Num > 63 || !Readable(Field.Data, (size_t)Field.Num * sizeof(wchar_t)))
                continue;
            for (int i = 0; i < Total; i++)
            {
                if (_wcsicmp(Field.Data, Options[i]) != 0)
                    continue;
                wcsncpy_s(Out, Field.Data, 64);
                return true;
            }
        }
        return false;
    }

    void DumpSettingArrays(UObj* Setting)
    {
        Log("[Settings] the quality presets row is at %p, its arrays are:", Setting);
        for (size_t Offset = 0x40; Offset + sizeof(FTArray) <= 0x300; Offset += 8)
        {
            if (!Readable((uint8_t*)Setting + Offset, sizeof(FTArray)))
                break;
            auto Candidate = (FTArray*)((uint8_t*)Setting + Offset);
            if (!Candidate->Data || Candidate->Num < 1 || Candidate->Num > 64 ||
                Candidate->Max < Candidate->Num || Candidate->Max > 4096 ||
                !Readable(Candidate->Data, (size_t)Candidate->Num * sizeof(void*)))
                continue;
            Log("[Settings]   +0x%llX: %d of %d (%p)", (unsigned long long)Offset, Candidate->Num, Candidate->Max, Candidate->Data);
        }
        for (size_t Offset = 0x40; Offset + sizeof(FStr) <= 0x300; Offset += 8)
        {
            if (!Readable((uint8_t*)Setting + Offset, sizeof(FStr)))
                break;
            auto& Field = *(FStr*)((uint8_t*)Setting + Offset);
            if (!Field.Data || Field.Num < 1 || Field.Num > 63 || !Readable(Field.Data, (size_t)Field.Num * sizeof(wchar_t)))
                continue;
            bool bText = true;
            for (int i = 0; i < Field.Num - 1 && bText; i++)
                bText = Field.Data[i] >= 32 && Field.Data[i] < 127;
            if (bText)
                Log("[Settings]   +0x%llX = \"%ls\"", (unsigned long long)Offset, Field.Data);
        }
    }

    bool TextToWide(const FText& Value, wchar_t (&Out)[64])
    {
        Out[0] = 0;
        if (!TextLibraryDefault || !TextToStringFunc)
            return false;
        struct { FText In; FStr Result; } Convert{};
        Convert.In = Value;
        ProcessEvent(TextLibraryDefault, TextToStringFunc, &Convert);
        bool bOk = false;
        if (Convert.Result.Data && Convert.Result.Num > 0 && Convert.Result.Num < 64)
        {
            wcsncpy_s(Out, Convert.Result.Data, 64);
            bOk = true;
        }
        if (Convert.Result.Data)
            Tellurium::Unreal::FMemory::Free(Convert.Result.Data);
        return bOk;
    }

    bool LooksLikeText(const FText& Value)
    {
        if (!Value.Data || !Value.Controller || Value.Flags > 0x3F)
            return false;
        if (!Readable(Value.Data, 0x20) || !Readable(Value.Controller, 0x10))
            return false;
        int References = *(int*)((uint8_t*)Value.Controller + 8);
        return References >= 1 && References <= 100000;
    }

    void LogPresetTexts(UObj* Setting, const wchar_t* Why)
    {
        Log("[Settings] quality presets labels (%ls):", Why);
        const size_t Offsets[] = { 0x40, 0xB8, 0x110, 0x120 };
        for (size_t Offset : Offsets)
        {
            if (!Readable((uint8_t*)Setting + Offset, sizeof(FTArray)))
                continue;
            auto Array = (FTArray*)((uint8_t*)Setting + Offset);
            if (!Array->Data || Array->Num < 1 || Array->Num > 16 || Array->Max < Array->Num || Array->Max > 64)
                continue;
            if (!Readable(Array->Data, (size_t)Array->Num * sizeof(FText)))
                continue;
            auto Items = (FText*)Array->Data;
            for (int i = 0; i < Array->Num; i++)
            {
                if (!LooksLikeText(Items[i]))
                    continue;
                wchar_t Name[64] = L"";
                if (!TextToWide(Items[i], Name))
                    continue;
                Log("[Settings]   +0x%llX [%d of %d] = \"%ls\"", (unsigned long long)Offset, i, Array->Num, Name);
            }
        }
    }

    bool RenamePresetOption(UObj* Setting)
    {
        const size_t Offsets[] = { 0x120, 0x110, 0xB8, 0x40 };
        int Renamed = 0;
        for (size_t Offset : Offsets)
        {
            if (!Readable((uint8_t*)Setting + Offset, sizeof(FTArray)))
                continue;
            auto Array = (FTArray*)((uint8_t*)Setting + Offset);
            if (!Array->Data || Array->Num < 1 || Array->Num > 16 || Array->Max < Array->Num || Array->Max > 64)
                continue;
            if (!Readable(Array->Data, (size_t)Array->Num * sizeof(FText)))
                continue;
            auto Items = (FText*)Array->Data;
            for (int i = 0; i < Array->Num; i++)
            {
                if (!LooksLikeText(Items[i]))
                    continue;
                wchar_t Current[64] = L"";
                if (!TextToWide(Items[i], Current) || _wcsicmp(Current, L"Custom") != 0)
                    continue;
                auto Replacement = Text(L"Performance", L"ShatterQualityPerformance");
                if (Replacement.Controller)
                    InterlockedIncrement((volatile LONG*)((uint8_t*)Replacement.Controller + 8));
                Items[i] = Replacement;
                Renamed++;
                Log("[Settings] the quality presets row: \"%ls\" (option %d of %d at +0x%llX) now reads Performance",
                    Current, i, Array->Num, (unsigned long long)Offset);
            }
        }
        return Renamed > 0;
    }

    void LogQualityVTable(UObj* Setting)
    {
        auto VTable = *(void***)Setting;
        uint64_t Base = (uint64_t)GetModuleHandleW(nullptr);
        if (!VTable || !Readable(VTable, sizeof(void*) * 12))
        {
            Log("[Settings] the quality presets row has no vtable to log");
            return;
        }
        Log("[Settings] the quality presets row's vtable is module+0x%llX:", (unsigned long long)((uint64_t)VTable - Base));
        for (int i = 0; i < 12; i++)
            Log("[Settings]   vtable[%d] = module+0x%llX", i, (unsigned long long)((uint64_t)VTable[i] - Base));
    }

    void PatchQualityRow()
    {
        if (bQualityRowAdded || bQualityRowRenamed || QualityRowAttempts >= 8)
            return;
        UObj* Setting = nullptr;
        for (int i = 0; i < AllGameSettingCount && !Setting; i++)
            if (DevNameHas(AllGameSettings[i], L"qualitypreset"))
                Setting = AllGameSettings[i];
        if (!Setting)
            return;
        QualityRowAttempts++;
        wchar_t ClassName[160] = L"?";
        if (Setting->Class)
            NameToString(Setting->Class->Name, ClassName, 160);
        if (wcsstr(ClassName, L"Collection") || wcsstr(ClassName, L"Enum") || !wcsstr(ClassName, L"Discrete"))
        {
            Log("[Settings] the quality presets row is a %ls, so Performance stays in the Shatter tab", ClassName);
            QualityRowAttempts = 8;
            return;
        }
        int Num = OptionCount(Setting);
        if (Num < 2)
        {
            if (RenamePresetOption(Setting))
            {
                bQualityRowRenamed = true;
                QualityRow = Setting;
                QualityRowIndex = Setting->InternalIndex;
                QualityRowSerial = SerialAt(QualityRowIndex);
                QualityRowAttempts = 8;
                LogPresetTexts(Setting, L"after the rename");
                LogQualityVTable(Setting);
            }
            else
            {
                Log("[Settings] the quality presets row (%ls) has %d values and %d labels, no Performance yet",
                    ClassName, Num, CountAt(Setting, OptionTextCountOffset, 64));
                if (QualityRowAttempts >= 4 && !bQualityRowDumped)
                {
                    bQualityRowDumped = true;
                    DumpSettingArrays(Setting);
                    LogPresetTexts(Setting, L"nothing renamed yet");
                    LogQualityVTable(Setting);
                }
            }
            return;
        }
        wchar_t Sample[24] = L"";
        OptionValueAt(Setting, 0, Sample);
        bool bNumeric = Sample[0] != 0;
        double Highest = 0;
        int Decimals = 0;
        for (int i = 0; bNumeric && i < Num; i++)
        {
            wchar_t Value[24] = L"";
            if (!OptionValueAt(Setting, i, Value))
            {
                bNumeric = false;
                break;
            }
            wchar_t* End = nullptr;
            double Number = wcstod(Value, &End);
            if (!End || *End != 0)
            {
                bNumeric = false;
                break;
            }
            auto Dot = wcschr(Value, L'.');
            int Count = Dot ? (int)wcslen(Dot + 1) : 0;
            if (Count > Decimals)
                Decimals = Count;
            if (Number > Highest)
                Highest = Number;
        }
        if (bNumeric)
        {
            wchar_t Format[8];
            swprintf_s(Format, L"%%.%df", Decimals);
            swprintf_s(QualityRowValue, Format, Highest + 1);
            ExtendNumberArray(Setting, Highest + 1);
        }
        else
            wcsncpy_s(QualityRowValue, L"Performance", 32);
        AddGameOption(Setting, QualityRowValue, L"Performance", L"ShatterQualityPerformance");
        QualityRow = Setting;
        QualityRowIndex = Setting->InternalIndex;
        QualityRowSerial = SerialAt(QualityRowIndex);
        bQualityRowAdded = true;
        wchar_t Current[64] = L"";
        if (ReadRowValue(Setting, Current))
        {
            wcsncpy_s(LastQualityRowValue, Current, 64);
            bQualityRowSeen = true;
            if (_wcsicmp(Current, QualityRowValue) == 0)
                Tellurium::CustomSettings::Settings.bPerformanceMode = true;
            else
                Log("[Settings] the quality presets row is on \"%ls\"", Current);
        }
        else
            Log("[Settings] couldn't read which option the quality presets row is on, so it won't drive performance mode");
        Log("[Settings] quality presets (%ls): added Performance as \"%ls\" (%d options)",
            ClassName, QualityRowValue, OptionCount(Setting));
    }

    void SyncQualityRow()
    {
        auto Setting = QualityRow;
        if (!Setting || !IsAlive(Setting, QualityRowIndex, QualityRowSerial))
            return;
        if (!QualityRowValue[0])
            return;
        static ULONGLONG Next = 0;
        ULONGLONG Now = GetTickCount64();
        if (Now < Next)
            return;
        Next = Now + 500;
        wchar_t Current[64] = L"";
        if (!ReadRowValue(Setting, Current) || !Current[0])
            return;
        if (!bQualityRowSeen)
        {
            bQualityRowSeen = true;
            wcsncpy_s(LastQualityRowValue, Current, 64);
            return;
        }
        if (_wcsicmp(Current, LastQualityRowValue) == 0)
            return;
        wcsncpy_s(LastQualityRowValue, Current, 64);
        auto& S = Tellurium::CustomSettings::Settings;
        bool bOurs = _wcsicmp(Current, QualityRowValue) == 0;
        if (bOurs == S.bPerformanceMode)
            return;
        S.bPerformanceMode = bOurs;
        Tellurium::CustomSettings::Save();
        Log("[Settings] the quality presets row picked \"%ls\", performance mode %ls", Current, bOurs ? L"on" : L"off");
    }

    UObj* SettingClassCache[1024]{};
    bool SettingClassIs[1024]{};

    bool LooksLikeSetting(UObj* Object)
    {
        if (!Object || ((uintptr_t)Object & 7) || (uintptr_t)Object < 0x10000)
            return false;
        auto Class = Object->Class;
        if (!Class || ((uintptr_t)Class & 7) || (uintptr_t)Class < 0x10000)
            return false;
        size_t Slot = ((uintptr_t)Class >> 4) & 1023;
        for (size_t Probe = 0; Probe < 1024; Probe++, Slot = (Slot + 1) & 1023)
        {
            if (SettingClassCache[Slot] == Class)
                return SettingClassIs[Slot];
            if (!SettingClassCache[Slot])
            {
                auto ClassClass = CollectionClass ? CollectionClass->Class : nullptr;
                auto Meta = Class->Class;
                if (!ClassClass || !Meta || (Meta != ClassClass && Meta->Class != ClassClass))
                    return false;
                wchar_t Name[128];
                NameToString(Class->Name, Name, 128);
                bool bIs = wcsstr(Name, L"FortSetting") != nullptr;
                SettingClassCache[Slot] = Class;
                SettingClassIs[Slot] = bIs;
                return bIs;
            }
        }
        return false;
    }

    bool SafeLooksLikeSetting(UObj* Object)
    {
        __try { return LooksLikeSetting(Object); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }

    bool CandidateMatches(const FTArray* Candidate, const void* Contains)
    {
        __try
        {
            auto Data = (void**)Candidate->Data;
            for (int i = 0; i < Candidate->Num; i++)
            {
                if (Contains ? Data[i] == Contains : !LooksLikeSetting((UObj*)Data[i]))
                    return Contains != nullptr;
            }
            return Contains == nullptr;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }

    FTArray* FindSettingsArray(UObj* Object, const void* Contains, size_t Size)
    {
        FTArray* Best = nullptr;
        int BestCount = 0;
        __try
        {
            int32_t ClassSize = Object->Class ? *(int32_t*)((uint8_t*)Object->Class + 0x58) : 0;
            if (ClassSize >= (int32_t)sizeof(UObj) && (size_t)ClassSize < Size)
                Size = (size_t)ClassSize;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {}
        bool bWhole = Readable(Object, Size);
        for (size_t Offset = 0; Offset + sizeof(FTArray) <= Size; Offset += 8)
        {
            if (!bWhole && !Readable((uint8_t*)Object + Offset, sizeof(FTArray)))
                break;
            auto Candidate = (FTArray*)((uint8_t*)Object + Offset);
            int Num = Candidate->Num;
            if (!Candidate->Data || Num < 1 || Num > 1024 || Candidate->Max < Num)
                continue;
            if (!CandidateMatches(Candidate, Contains))
                continue;
            if (Contains)
                return Candidate;
            if (Num > BestCount)
                Best = Candidate, BestCount = Num;
        }
        return Best;
    }

    UObj* AllGameSettings[1024];
    int AllGameSettingCount = 0;
    bool bLoggedGameSettings = false;
    bool bLoggedQualityPresets = false;

    void CollectGameSettings(UObj* Object, int Depth)
    {
        if (!Object || Depth > 4 || AllGameSettingCount >= 1024 || !SafeLooksLikeSetting(Object))
            return;
        for (int i = 0; i < AllGameSettingCount; i++)
            if (AllGameSettings[i] == Object)
                return;
        AllGameSettings[AllGameSettingCount++] = Object;
        auto Children = FindSettingsArray(Object, nullptr, 0x400);
        for (int i = 0; Children && i < Children->Num; i++)
            CollectGameSettings((UObj*)((void**)Children->Data)[i], Depth + 1);
    }

    bool DevNameHas(UObj* Setting, const wchar_t* Needle)
    {
        __try
        {
            auto& Dev = *(FStr*)((uint8_t*)Setting + SettingDevName);
            if (!Dev.Data || Dev.Num < 1 || Dev.Num > 200 || !Readable(Dev.Data, sizeof(wchar_t)))
                return false;
            wchar_t Lower[200];
            int Length = 0;
            for (; Length < 199 && Length < Dev.Num && Dev.Data[Length]; Length++)
                Lower[Length] = (wchar_t)towlower(Dev.Data[Length]);
            Lower[Length] = 0;
            return wcsstr(Lower, Needle) != nullptr;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }

    void LogGameSettings()
    {
        if (bLoggedGameSettings)
            return;
        bLoggedGameSettings = true;
        Log("[Settings] the game's registry has %d settings", AllGameSettingCount);
        for (int i = 0; i < AllGameSettingCount && i < 300; i++)
        {
            auto& Dev = *(FStr*)((uint8_t*)AllGameSettings[i] + SettingDevName);
            wchar_t Name[160] = L"?";
            if (Dev.Data && Dev.Num > 0 && Dev.Num < 160 && Readable(Dev.Data, (size_t)Dev.Num * sizeof(wchar_t)))
                wcsncpy_s(Name, Dev.Data, 160);
            wchar_t ClassName[128] = L"?";
            if (AllGameSettings[i]->Class)
                NameToString(AllGameSettings[i]->Class->Name, ClassName, 128);
            Log("[Settings]   %ls (%ls)", Name, ClassName);
        }
    }

    void AddGameOption(UObj* Setting, const wchar_t* Value, const wchar_t* Label, const wchar_t* Key)
    {
        auto OptionValue = MakeString(Value);
        auto OptionText = Text(Label, _wcsdup(Key));
        At<void(*)(UObj*, FStr*, FText*)>(AddOptionRva)(Setting, &OptionValue, &OptionText);
    }

    bool bPerformanceRowAdded = false;

    bool DevNameIs(UObj* Setting, const wchar_t* Name)
    {
        __try
        {
            auto& Dev = *(FStr*)((uint8_t*)Setting + SettingDevName);
            if (!Dev.Data || Dev.Num < 1 || Dev.Num > 200 || !Readable(Dev.Data, (size_t)Dev.Num * sizeof(wchar_t)))
                return false;
            return _wcsicmp(Dev.Data, Name) == 0;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }

    void AttachPerformanceRow()
    {
        if (bPerformanceRowAdded)
            return;
        UObj* Collection = nullptr;
        for (int i = 0; i < AllGameSettingCount && !Collection; i++)
            if (DevNameIs(AllGameSettings[i], L"GraphicsQuality"))
                Collection = AllGameSettings[i];
        if (!Collection)
            return;
        bPerformanceRowAdded = true;
        AddBool(Collection, PerformanceMode, L"ShatterGraphicsPerformance", L"Performance",
            L"Performance mode lowers graphical detail to improve frame rate and reduce memory use, at the cost of visual quality.",
            false);
        Log("[Settings] added the Performance row under the Graphics Quality rows");
    }

    void AddPreferredSlotRows(UObj* Slots)
    {
        AddBool(Slots, PreferredSlots, L"ShatterPreferredSlots", L"Preferred Item Slots",
            L"Allows you to assign a preferred inventory slot for a weapon or item type. On pick up, your preferred item will be placed into its preferred inventory slot.\n\n"
            L"Unassigned items will be placed in the first available quickbar slot and rearranged if a preferred item type is picked up.",
            false);
        static const wchar_t* SlotTypeNames[] = { L"Unassigned", L"Assault Rifle", L"Shotgun", L"SMG", L"Pistol", L"Sniper/Bow", L"Launcher", L"Utility", L"Consumable Item" };
        struct FLoadoutRow { int Id; const wchar_t* Name; const wchar_t* Label; const wchar_t* Description; int Default; };
        static const FLoadoutRow LoadoutRows[] = {
            { LoadoutSlot1, L"ShatterLoadoutSlot1", L"Loadout Slot 1",
              L"Assign a weapon or item type to Slot 1 of your inventory.\n\nA common use for Slot 1: Assault Rifle.", 1 },
            { LoadoutSlot2, L"ShatterLoadoutSlot2", L"Loadout Slot 2",
              L"Assign a weapon or item type to Slot 2 of your inventory.\n\nA common use for Slot 2: Shotgun.", 2 },
            { LoadoutSlot3, L"ShatterLoadoutSlot3", L"Loadout Slot 3",
              L"Assign a weapon or item type to Slot 3 of your inventory.\n\nA common use for Slot 3: SMG.", 3 },
            { LoadoutSlot4, L"ShatterLoadoutSlot4", L"Loadout Slot 4",
              L"Assign a weapon or item type to Slot 4 of your inventory.\n\nA common use for Slot 4: Sniper/Bow.", 5 },
            { LoadoutSlot5, L"ShatterLoadoutSlot5", L"Loadout Slot 5",
              L"Assign a weapon or item type to Slot 5 of your inventory.\n\nA common use for Slot 5: Consumable Item.", 8 },
        };
        static wchar_t LoadoutDescriptions[5][768];
        for (int i = 0; i < 5; i++)
        {
            swprintf_s(LoadoutDescriptions[i], L"%s\n\n"
                L"• Rarity swapping will occur when picking up a higher rarity like-for-like item. Eg. Uncommon Pump Shotgun will swap for an Epic Pump Shotgun. The lower rarity item will be relocated to the first available slot.\n\n"
                L"• Preferred item slots will only be active until you have a complete loadout.", LoadoutRows[i].Description);
            AddNumber(Slots, LoadoutRows[i].Id, LoadoutRows[i].Name, LoadoutRows[i].Label, LoadoutDescriptions[i], 0, 8, 1, (float)LoadoutRows[i].Default, SlotTypeNames);
        }
    }

    UObj* GameSetting(const wchar_t* DevName)
    {
        for (int i = 0; i < AllGameSettingCount; i++)
            if (DevNameIs(AllGameSettings[i], DevName))
                return AllGameSettings[i];
        return nullptr;
    }

    int32_t FindNavigationTextOffset(UObj* SubtitlePage, UObj* PageClass)
    {
        int32_t Begin = *(int32_t*)((uint8_t*)CollectionClass + 0x58);
        int32_t End = *(int32_t*)((uint8_t*)PageClass + 0x58);
        if (Begin <= 0 || End <= Begin || End > 0x1000 || !Readable(SubtitlePage, End))
        {
            Log("[Settings] the page class sizes look wrong (%d to %d), the Configure label is left as is", Begin, End);
            return -1;
        }
        auto Game = GetModuleHandleW(nullptr);
        auto InGame = [Game](void* Object) {
            HMODULE Owner = nullptr;
            return Object && Readable(Object, 8) && GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                (LPCWSTR)*(void**)Object, &Owner) && Owner == Game;
        };
        for (int32_t Offset = (Begin + 7) & ~7; Offset + 0x18 <= End; Offset += 8)
        {
            auto Field = (void**)((uint8_t*)SubtitlePage + Offset);
            if (InGame(Field[0]) && InGame(Field[1]))
            {
                Log("[Settings] the page button label is at 0x%X (page-only part 0x%X to 0x%X)", Offset, Begin, End);
                return Offset;
            }
        }
        Log("[Settings] no button label in the page-only part 0x%X to 0x%X, the Configure label is left as is", Begin, End);
        return -1;
    }

    UObj* SlotsCombat = nullptr;
    int32_t SlotsCombatIndex = 0, SlotsCombatSerial = 0;

    bool SlotsPageAdded() { return IsAlive(SlotsCombat, SlotsCombatIndex, SlotsCombatSerial); }

    void AttachPreferredSlotsPage(UObj* Registry)
    {
        auto Combat = GameSetting(L"CombatCollection");
        auto SortRow = GameSetting(L"AutoSortConsumablesToRight");
        auto Subtitles = GameSetting(L"SubtitlePage");
        if (!Combat || !SortRow || !Subtitles || !Subtitles->Class || (Combat == SlotsCombat && SlotsPageAdded()))
            return;
        SlotsCombat = Combat;
        SlotsCombatIndex = Combat->InternalIndex;
        SlotsCombatSerial = SerialAt(Combat->InternalIndex);
        auto Existing = FindSettingsArray(Combat, SortRow, 0x400);
        for (int i = 0; Existing && i < Existing->Num; i++)
            if (DevNameIs(((UObj**)Existing->Data)[i], L"ShatterPreferredSlotsPage"))
                return;

        Mark("creating page", L"ShatterPreferredSlotsPage");
        auto Page = NewSetting(Subtitles->Class);
        if (!Page)
            return;
        Name(Page, L"ShatterPreferredSlotsPage", L"Preferred Item Slots",
            L"Preferred Item Slots allows you to assign a preferred slot for a weapon or item type. On pick up, your preferred item will be placed into its preferred inventory slot.\n\n"
            L"Press Configure to customize your inventory slots.");
        int32_t LabelOffset = FindNavigationTextOffset(Subtitles, Subtitles->Class);
        if (LabelOffset > 0)
        {
            auto Label = Text(L"Configure", L"ShatterPreferredSlotsPage_Navigation");
            At<void(*)(void*, FText*)>(AssignTextRva)((uint8_t*)Page + LabelOffset, &Label);
        }
        Mark("adding and initializing", L"ShatterPreferredSlotsPage");
        At<void(*)(UObj*, UObj*)>(AddSettingRva)(Combat, Page);
        auto Slots = NewCollection(L"ShatterSlotsCollection", L"Preferred Item Slots");
        if (Slots)
        {
            At<void(*)(UObj*, UObj*)>(AddSettingRva)(Page, Slots);
            AddPreferredSlotRows(Slots);
        }
        Mark("registering", L"ShatterPreferredSlotsPage");
        At<void(*)(UObj*, UObj*)>(RegisterSettingRva)(Registry, Page);

        auto Children = FindSettingsArray(Combat, Page, 0x400);
        auto Rows = Children ? (UObj**)Children->Data : nullptr;
        int SortIndex = -1, PageIndex = -1;
        for (int i = 0; Rows && i < Children->Num; i++)
        {
            if (Rows[i] == SortRow) SortIndex = i;
            if (Rows[i] == Page) PageIndex = i;
        }
        if (SortIndex < 0 || PageIndex <= SortIndex)
        {
            Log("[Settings] added the Preferred Item Slots row, but not above Sort Consumables (rows %d and %d)", SortIndex, PageIndex);
            return;
        }
        memmove(Rows + SortIndex + 1, Rows + SortIndex, (size_t)(PageIndex - SortIndex) * sizeof(UObj*));
        Rows[SortIndex] = Page;
        Log("[Settings] added the Preferred Item Slots row above Sort Consumables to Right");
    }

    UObj* MouseKeyboard = nullptr;
    int32_t MouseKeyboardIndex = 0, MouseKeyboardSerial = 0;
    struct FTrackedRow { UObj* Setting; int32_t Index, Serial; };
    FTrackedRow AngleRows[3]{};

    bool MouseKeyboardRowsAdded() { return IsAlive(MouseKeyboard, MouseKeyboardIndex, MouseKeyboardSerial); }

    constexpr uint64_t MakeInlineConditionRva = 0x4F1A640;
    constexpr uint64_t InlineConditionVTableRva = 0x6C90B80;
    constexpr int InlineConditionVTableSize = 6, GatherEditStateIndex = 4;
    constexpr uint64_t AddEditConditionRva = 0x4F22430;
    constexpr uint64_t RefreshEditableStateRva = 0x4F72800;
    void* DiagonalsConditionVTable[InlineConditionVTableSize]{};

    void __fastcall DiagonalsGatherEditState(void*, void*, uint8_t* State)
    {
        if (!Tellurium::CustomSettings::Settings.bUseCustomDiagonals)
            *State &= ~1;
    }

    void HideWithoutDiagonals(UObj* Setting, int Row)
    {
        if (!Setting)
            return;
        if (!DiagonalsConditionVTable[0])
        {
            memcpy(DiagonalsConditionVTable, At<void*>(InlineConditionVTableRva), sizeof(DiagonalsConditionVTable));
            DiagonalsConditionVTable[GatherEditStateIndex] = (void*)&DiagonalsGatherEditState;
        }
        Mark("adding the Custom Diagonals condition", nullptr);
        auto Controller = At<uint8_t*(*)()>(MakeInlineConditionRva)();
        if (!Controller)
            return;
        auto Object = Controller + 16;
        *(void***)Object = DiagonalsConditionVTable;
        if (!*(void**)(Object + 8))
        {
            *(void**)(Object + 8) = Object;
            *(void**)(Object + 16) = Controller;
            InterlockedIncrement((volatile long*)(Controller + 12));
        }
        FSharedRef Condition{ Object, Controller };
        At<void(*)(UObj*, FSharedRef*)>(AddEditConditionRva)(Setting, &Condition);
        InterlockedDecrement((volatile long*)(Controller + 8));
        At<void(*)(UObj*)>(RefreshEditableStateRva)(Setting);
        AngleRows[Row] = { Setting, Setting->InternalIndex, SerialAt(Setting->InternalIndex) };
    }

    void RefreshAngleRows()
    {
        bDiagonalsChanged = false;
        for (auto& Row : AngleRows)
            if (Row.Setting && IsAlive(Row.Setting, Row.Index, Row.Serial))
                At<void(*)(UObj*)>(RefreshEditableStateRva)(Row.Setting);
    }

    UObj* FindChildIn(UObj* Parent, const wchar_t* DevName)
    {
        __try
        {
            for (uint32_t Offset = 0; Offset + sizeof(FTArray) <= 0x400; Offset += 8)
            {
                auto Candidate = (FTArray*)((uint8_t*)Parent + Offset);
                if (!Candidate->Data || Candidate->Num < 1 || Candidate->Num > 256 || Candidate->Max < Candidate->Num)
                    continue;
                for (int i = 0; i < Candidate->Num; i++)
                {
                    auto Child = ((UObj**)Candidate->Data)[i];
                    if (SafeLooksLikeSetting(Child) && DevNameIs(Child, DevName))
                        return Child;
                }
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {}
        return nullptr;
    }

    UObj* ChildSetting(UObj* Parent, const wchar_t* DevName)
    {
        return Parent && Readable(Parent, 0x400) ? FindChildIn(Parent, DevName) : nullptr;
    }

    void AttachMouseKeyboardRows(UObj* Registry)
    {
        auto Tab = GameSetting(L"MouseAndKeyboardCollection");
        if (!Tab && Registry)
        {
            auto Dev = MakeString(L"MouseAndKeyboardCollection");
            Tab = At<UObj*(*)(UObj*, FStr*)>(FindSettingByDevNameRva)(Registry, &Dev);
            if (Dev.Data)
                Tellurium::Unreal::FMemory::Free(Dev.Data);
        }
        if (!Tab || (Tab == MouseKeyboard && MouseKeyboardRowsAdded()))
            return;
        auto Sensitivity = ChildSetting(Tab, L"MouseSensitivityCollection");
        auto Scoped = ChildSetting(Sensitivity, L"MouseScopedMultiplier");
        if (!Sensitivity)
        {
            static UObj* LoggedFor = nullptr;
            if (LoggedFor != Tab)
                LoggedFor = Tab, Log("[Settings] the Mouse & Keyboard collection %p has no Mouse Sensitivity section yet", Tab);
            return;
        }
        MouseKeyboard = Tab;
        MouseKeyboardIndex = Tab->InternalIndex;
        MouseKeyboardSerial = SerialAt(Tab->InternalIndex);
        auto Existing = FindSettingsArray(Tab, Sensitivity, 0x400);
        for (int i = 0; Existing && i < Existing->Num; i++)
            if (DevNameIs(((UObj**)Existing->Data)[i], L"ShatterDiagonalsCollection"))
                return;

        auto Build = AddScalar(Sensitivity, BuildSens, L"ShatterBuildSensitivity", L"Building Sensitivity",
            L"Adjusts your sensitivity while in Building Mode, as a percentage of your normal sensitivity.",
            10, 500, 5, 100, 1);
        auto Edit = AddScalar(Sensitivity, EditSens, L"ShatterEditSensitivity", L"Editing Sensitivity",
            L"Adjusts your sensitivity while in Edit Mode, as a percentage of your normal sensitivity.",
            10, 500, 5, 100, 1);
        auto Children = Build && Edit && Scoped ? FindSettingsArray(Sensitivity, Build, 0x400) : nullptr;
        auto Rows = Children ? (UObj**)Children->Data : nullptr;
        int ScopedIndex = -1, BuildIndex = -1;
        for (int i = 0; Rows && i < Children->Num; i++)
        {
            if (Rows[i] == Scoped) ScopedIndex = i;
            if (Rows[i] == Build) BuildIndex = i;
        }
        if (ScopedIndex >= 0 && BuildIndex == Children->Num - 2 && Rows[BuildIndex + 1] == Edit && BuildIndex > ScopedIndex + 1)
        {
            memmove(Rows + ScopedIndex + 3, Rows + ScopedIndex + 1, (size_t)(BuildIndex - ScopedIndex - 1) * sizeof(UObj*));
            Rows[ScopedIndex + 1] = Build;
            Rows[ScopedIndex + 2] = Edit;
        }

        Mark("registering", L"ShatterBuildSensitivity");
        if (Build)
            At<void(*)(UObj*, UObj*)>(RegisterSettingRva)(Registry, Build);
        if (Edit)
            At<void(*)(UObj*, UObj*)>(RegisterSettingRva)(Registry, Edit);

        auto Movement = NewCollection(L"ShatterDiagonalsCollection", L"Custom Diagonals");
        if (!Movement)
            return;
        At<void(*)(UObj*, UObj*)>(AddSettingRva)(Tab, Movement);
        AddBool(Movement, Diagonals, L"ShatterUseDiagonals", L"Use Custom Diagonals",
            L"Uses the angles below for diagonal and sideways movement. When off, the default movement directions are used.",
            true);
        HideWithoutDiagonals(AddScalar(Movement, ForwardAngle, L"ShatterForwardAngle", L"Forward Diagonal Angle",
            L"Adjusts the direction you move while holding forward and a strafe key. 45 is a standard diagonal.", 0, 90, 1, 45, 2), 0);
        HideWithoutDiagonals(AddScalar(Movement, StrafeAngle, L"ShatterStrafeAngle", L"Strafe Angle",
            L"Adjusts the direction you move while holding only a strafe key. 90 is straight sideways.", 0, 180, 1, 90, 2), 1);
        HideWithoutDiagonals(AddScalar(Movement, BackwardAngle, L"ShatterBackwardAngle", L"Backward Diagonal Angle",
            L"Adjusts the direction you move while holding backward and a strafe key. 135 is a standard diagonal.", 90, 180, 1, 135, 2), 2);
        Mark("registering", L"ShatterDiagonalsCollection");
        At<void(*)(UObj*, UObj*)>(RegisterSettingRva)(Registry, Movement);
        Log("[Settings] added Building/Editing Sensitivity and Custom Diagonals to the Mouse & Keyboard tab");
    }

    void PatchGameSettings(UObj* Registry)
    {
        bool bRowsDone = FrameRateSetting && (bQualityRowAdded || QualityRowAttempts >= 8);
        if (bRowsDone && bPerformanceRowAdded && SlotsPageAdded() && MouseKeyboardRowsAdded())
            return;
        if (!Registry)
            Registry = GameSettingsRegistry;
        if (!Registry)
            return;
        if (Registry == GameSettingsRegistry && !IsAlive(Registry, GameSettingsRegistryIndex, GameSettingsRegistrySerial))
        {
            GameSettingsRegistry = nullptr;
            return;
        }
        ULONGLONG Now = GetTickCount64();
        if (Now < NextGameSettingsScan)
            return;
        NextGameSettingsScan = Now + 1500;
        GameSettingsScans++;
        Mark("scanning the registry");

        auto Top = FindShatterCollection(Registry);
        if (!Top)
            return;
        auto Owners = FindSettingsArray(Registry, Top, 0x1000);
        if (!Owners)
            Owners = FindSettingsArray(Registry, nullptr, 0x1000);
        if (!Owners)
        {
            Log("[Settings] couldn't find the game's settings list, the frame rate limit is unchanged");
            return;
        }
        AllGameSettingCount = 0;
        for (int i = 0; i < Owners->Num; i++)
            CollectGameSettings((UObj*)((void**)Owners->Data)[i], 0);
        LogGameSettings();

        for (int i = 0; i < AllGameSettingCount && !bLoggedQualityPresets; i++)
        {
            auto Setting = AllGameSettings[i];
            if (!DevNameHas(Setting, L"qualitypreset"))
                continue;
            bLoggedQualityPresets = true;
            wchar_t PresetClass[160] = L"?";
            if (Setting->Class)
                NameToString(Setting->Class->Name, PresetClass, 160);
            Log("[Settings] the quality presets row is a %ls with %d options", PresetClass, OptionCount(Setting));
        }

        PatchQualityRow();
        __try { AttachPerformanceRow(); }
        __except (LogCrash(GetExceptionInformation(), "adding the Performance row")) {}
        __try { AttachPreferredSlotsPage(Registry); }
        __except (LogCrash(GetExceptionInformation(), "adding the Preferred Item Slots row")) {}
        __try { AttachMouseKeyboardRows(Registry); }
        __except (LogCrash(GetExceptionInformation(), "adding the Mouse & Keyboard rows")) {}

        for (int i = 0; i < AllGameSettingCount; i++)
        {
            auto Setting = AllGameSettings[i];
            if (!DevNameHas(Setting, L"framerate"))
                continue;
            FrameRateSetting = Setting;
            if (Has360Option(Setting))
                return;
            wchar_t ClassName[160] = L"?";
            if (Setting->Class)
                NameToString(Setting->Class->Name, ClassName, 160);
            if (wcsstr(ClassName, L"Enum"))
            {
                Log("[Settings] the frame rate limit is a %ls, not a number row, so no 360 option", ClassName);
                return;
            }
            wchar_t Sample[24] = L"";
            OptionValueAt(Setting, 0, Sample);
            int Decimals = 6;
            if (Sample[0])
            {
                auto Dot = wcschr(Sample, L'.');
                int Count = Dot ? (int)wcslen(Dot + 1) : 0;
                Decimals = Count > 0 && Count <= 6 ? Count : 0;
            }
            wchar_t Format[8];
            swprintf_s(Format, L"%%.%df", Decimals);
            wchar_t OptionValue[32];
            swprintf_s(OptionValue, Format, 360.0);
            bool bNumber = ExtendNumberArray(Setting, 360.0);
            AddGameOption(Setting, OptionValue, L"360 FPS", L"ShatterFrameRate360");
            bool bMoved = MoveLastOptionUp(Setting, OptionValue);
            Log("[Settings] frame rate limit (%ls, %d options): \"%ls\" added%s (number array: %s, first option \"%ls\")",
                ClassName, OptionCount(Setting), OptionValue, bMoved ? " in front of Unlimited" : " at the end",
                bNumber ? "yes" : "none found", Sample);
            return;
        }
        if (GameSettingsScans <= 8)
            Log("[Settings] frame rate limit: not in the registry yet (scan %d, %d settings found)",
                GameSettingsScans, AllGameSettingCount);
    }

    void SafePatchGameSettings(UObj* Registry)
    {
        int ScansBefore = GameSettingsScans;
        __try { PatchGameSettings(Registry); }
        __except (LogCrash(GetExceptionInformation(), "extending the game's settings")) {}
        if (GameSettingsScans != ScansBefore)
            NextGameSettingsScan = GetTickCount64() + 1500;
    }

    bool AttachRowsForFilter(UObj* Tab)
    {
        auto Registry = *(UObj**)((uint8_t*)Tab + ShimRegistry);
        auto Top = Registry ? FindShatterCollection(Registry) : nullptr;
        auto Owners = Top ? FindSettingsArray(Registry, Top, 0x1000) : nullptr;
        if (!Owners)
            return false;
        AllGameSettingCount = 0;
        for (int i = 0; i < Owners->Num; i++)
            CollectGameSettings((UObj*)((void**)Owners->Data)[i], 0);
        bool bHad = MouseKeyboardRowsAdded();
        AttachMouseKeyboardRows(Registry);
        return !bHad && MouseKeyboardRowsAdded();
    }

    bool SafeAttachRowsForFilter(UObj* Tab)
    {
        __try { return AttachRowsForFilter(Tab); }
        __except (LogCrash(GetExceptionInformation(), "adding the Mouse & Keyboard rows before a page's list")) { return false; }
    }

    using OnInitializeFn = void(__fastcall*)(UObj*, UObj*);
    OnInitializeFn OriginalOnInitialize = nullptr;
    volatile bool bBuildFailed = false;

    void SafeBuild(UObj* Registry, UObj* LocalPlayer)
    {
        if (bBuildFailed)
            return;
        Log("[Settings] building the Shatter settings (registry %p, local player %p)", Registry, LocalPlayer);
        __try { BuildCollection(Registry, LocalPlayer); }
        __except (LogCrash(GetExceptionInformation(), "building the Shatter settings")) { bBuildFailed = true; }
    }

    void __fastcall OnInitializeHook(UObj* Registry, UObj* LocalPlayer)
    {
        OriginalOnInitialize(Registry, LocalPlayer);
        SafeBuild(Registry, LocalPlayer);
        GameSettingsRegistry = Registry;
        GameSettingsRegistryIndex = Registry->InternalIndex;
        GameSettingsRegistrySerial = SerialAt(Registry->InternalIndex);
        SafePatchGameSettings(Registry);
    }

    using FilterFn = void(__fastcall*)(UObj*, void*);
    FilterFn OriginalFilter = nullptr;
    void** PatchedShimVTable = nullptr;
    volatile bool bAddingTab = false;
    FName TabName{};

    UObj* volatile OurContent = nullptr;
    volatile int32_t OurContentIndex = 0, OurContentSerial = 0;
    UObj* volatile OurMenu = nullptr;
    volatile int32_t OurMenuIndex = 0, OurMenuSerial = 0;

    bool IsAlive(UObj* Object, int32_t Index, int32_t Serial)
    {
        return Object && ObjectAt(Index) == Object && SerialAt(Index) == Serial;
    }

    bool bResolutionStarted = false;
    ULONGLONG NextConsoleSearch = 0;

    UObj* ConsoleFunction = nullptr;
    UObj* ConsoleLibrary = nullptr;

    bool FindConsoleFunction()
    {
        if (ConsoleFunction && ConsoleLibrary)
            return true;
        ULONGLONG Now = GetTickCount64();
        if (Now < NextConsoleSearch)
            return false;
        NextConsoleSearch = Now + 5000;
        if (!ConsoleFunction)
            ConsoleFunction = FindFunction(L"ExecuteConsoleCommand", L"KismetSystemLibrary");
        if (!ConsoleLibrary)
            ConsoleLibrary = FindObject(L"Default__KismetSystemLibrary");
        return ConsoleFunction && ConsoleLibrary;
    }

    void RunConsoleCommand(const wchar_t* Command, bool bEcho = true)
    {
        if (!FindConsoleFunction())
        {
            Log("[Settings] the console command function isn't there, no console command");
            return;
        }
        auto Player = (uint8_t*)LocalPlayer();
        struct { UObj* WorldContextObject; FStr Command; UObj* SpecificPlayer; } Params{};
        Params.WorldContextObject = World();
        Params.Command = MakeString(Command);
        Params.SpecificPlayer = Player ? *(UObj**)(Player + 0x30) : nullptr;
        ProcessEvent(ConsoleLibrary, ConsoleFunction, &Params);
        if (Params.Command.Data)
            Tellurium::Unreal::FMemory::Free(Params.Command.Data);
        if (bEcho)
            Log("[Settings] %ls", Command);
    }

    constexpr int GetProjectionIndex = 0x2B8 / 8;
    using GetProjectionFn = bool(__fastcall*)(UObj*, void*, int, uint8_t*);
    GetProjectionFn OriginalGetProjection = nullptr;
    void** HookedProjectionVTable = nullptr;
    volatile float StretchScale = 1.f;

    bool __fastcall GetProjectionHook(UObj* Player, void* Viewport, int Pass, uint8_t* Data)
    {
        bool bResult = OriginalGetProjection(Player, Viewport, Pass, Data);
        __try
        {
            auto& S = Tellurium::CustomSettings::Settings;
            if (bResult && Data && S.bCustomResolution && S.ResolutionWidth > 0 && S.ResolutionHeight > 0)
            {
                auto Rect = (int32_t*)(Data + 0x90);
                int W = Rect[2] - Rect[0], H = Rect[3] - Rect[1];
                if (W > 0 && H > 0)
                {
                    float Scale = ((float)W / (float)H) / ((float)S.ResolutionWidth / (float)S.ResolutionHeight);
                    if (Scale > 0.25f && Scale < 4.f)
                    {
                        *(float*)(Data + 0x50) *= Scale;
                        StretchScale = Scale;
                    }
                }
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {}
        return bResult;
    }

    void HookProjection()
    {
        auto Player = LocalPlayer();
        if (!Player || !Player->VTable)
            return;
        void** VTable = Player->VTable;
        if (VTable == HookedProjectionVTable || VTable[GetProjectionIndex] == (void*)&GetProjectionHook)
            return;
        if (!OriginalGetProjection)
            OriginalGetProjection = (GetProjectionFn)VTable[GetProjectionIndex];
        else if (VTable[GetProjectionIndex] != (void*)OriginalGetProjection)
        {
            Log("[Settings] stretched resolution: another LocalPlayer type, not hooked (vtable module+0x%llX)",
                (unsigned long long)((uint8_t*)VTable - (uint8_t*)Base));
            HookedProjectionVTable = VTable;
            return;
        }
        DWORD OldProtect;
        VirtualProtect(&VTable[GetProjectionIndex], sizeof(void*), PAGE_READWRITE, &OldProtect);
        VTable[GetProjectionIndex] = (void*)&GetProjectionHook;
        VirtualProtect(&VTable[GetProjectionIndex], sizeof(void*), OldProtect, &OldProtect);
        HookedProjectionVTable = VTable;
        Log("[Settings] stretched resolution: hooked GetProjectionData (LocalPlayer vtable module+0x%llX)",
            (unsigned long long)((uint8_t*)VTable - (uint8_t*)Base));
    }

    int LastScreenPercentage = -1;

    void ApplyResolution(bool bForce = false)
    {
        auto& S = Tellurium::CustomSettings::Settings;
        int ScreenHeight = GetSystemMetrics(SM_CYSCREEN);
        if (ScreenHeight < 200)
            ScreenHeight = 1080;
        int Percent = 100;
        if (S.bCustomResolution)
        {
            Percent = (int)lroundf(100.f * (float)S.ResolutionHeight / (float)ScreenHeight);
            Percent = Percent < 10 ? 10 : Percent > 100 ? 100 : Percent;
        }
        else if (LastScreenPercentage < 0)
            return;
        if (!bForce && Percent == LastScreenPercentage)
            return;
        LastScreenPercentage = Percent;
        Log("[Settings] stretched resolution %s: %dx%d, 3D render %d%% of %d px, stretch x%.3f", S.bCustomResolution ? "on" : "off",
            S.ResolutionWidth, S.ResolutionHeight, Percent, ScreenHeight, (double)StretchScale);
        wchar_t Command[48];
        swprintf_s(Command, L"r.ScreenPercentage %d", Percent);
        RunConsoleCommand(Command);
    }

    UObj* ResolutionWorld = nullptr;
    ULONGLONG ResolutionReassertAt = 0;

    void ReassertResolution()
    {
        HookProjection();
        auto CurrentWorld = World();
        ULONGLONG Now = GetTickCount64();
        if (CurrentWorld != ResolutionWorld)
        {
            ResolutionWorld = CurrentWorld;
            ResolutionReassertAt = Now + 3000;
            return;
        }
        if (!ResolutionReassertAt || Now < ResolutionReassertAt)
            return;
        ResolutionReassertAt = 0;
        if (Tellurium::CustomSettings::Settings.bCustomResolution && FindConsoleFunction())
            ApplyResolution(true);
    }

    enum EQualityGroup { QViewDistance, QShadow, QPostProcess, QFoliage, QEffects, QTexture, QualityGroupCount };
    const wchar_t* const QualityGroupCommand[QualityGroupCount] = {
        L"sg.ViewDistanceQuality", L"sg.ShadowQuality", L"sg.PostProcessQuality", L"sg.FoliageQuality", L"sg.EffectsQuality", L"sg.TextureQuality" };
    const wchar_t* const QualityGroupGetter[QualityGroupCount] = {
        L"GetViewDistanceQuality", L"GetShadowQuality", L"GetPostProcessingQuality", L"GetFoliageQuality", L"GetVisualEffectQuality", L"GetTextureQuality" };
    int GameQuality(int Group);

    bool bPerformanceApplied = false;
    ULONGLONG NextPerformanceReassert = 0;

    struct FPerformanceCommand { const wchar_t* On; const wchar_t* Off; int OffGroup; };
    const FPerformanceCommand PerformanceCommands[] = {
        { L"r.Shadow.MaxResolution 128", nullptr, QShadow },
        { L"r.EmitterSpawnRateScale 0", L"r.EmitterSpawnRateScale 1", -1 },
        { L"sg.EffectsQuality 0", nullptr, QEffects },
        { L"foliage.DensityScale 0", nullptr, QFoliage },
        { L"grass.densityscale 0", nullptr, -1 },
        { L"r.Streaming.PoolSize 0", nullptr, QTexture },
    };
    constexpr int PerformanceCommandCount = (int)(sizeof(PerformanceCommands) / sizeof(PerformanceCommands[0]));

    void ApplyPerformance()
    {
        auto& S = Tellurium::CustomSettings::Settings;
        bool bWant = S.bPerformanceMode;
        ULONGLONG Now = GetTickCount64();
        bool bChanged = bWant != bPerformanceApplied;
        if (!bChanged && (!bWant || Now < NextPerformanceReassert))
            return;
        if (!FindConsoleFunction())
        {
            if (bChanged)
                Log("[Settings] performance mode is waiting for the console command function");
            return;
        }
        bPerformanceApplied = bWant;
        NextPerformanceReassert = Now + 15000;
        for (int i = 0; i < PerformanceCommandCount; i++)
        {
            auto& Command = PerformanceCommands[i];
            if (bWant)
                RunConsoleCommand(Command.On, bChanged);
            else if (Command.OffGroup >= 0)
            {
                wchar_t Reset[64];
                swprintf_s(Reset, L"%s %d", QualityGroupCommand[Command.OffGroup], GameQuality(Command.OffGroup));
                RunConsoleCommand(Reset, bChanged);
            }
            else if (Command.Off)
                RunConsoleCommand(Command.Off, bChanged);
        }
        if (bChanged)
            Log("[Settings] performance mode %ls (%d console settings)", bWant ? L"on" : L"off", PerformanceCommandCount);
    }

    UObj* UserSettingsDefault = nullptr;
    UObj* GetUserSettingsFunc = nullptr;
    UObj* QualityGetters[QualityGroupCount]{};

    int GameQuality(int Group)
    {
        __try
        {
            if (!UserSettingsDefault) UserSettingsDefault = FindObject(L"Default__GameUserSettings");
            if (!GetUserSettingsFunc) GetUserSettingsFunc = FindFunction(L"GetGameUserSettings", L"GameUserSettings");
            if (!QualityGetters[Group]) QualityGetters[Group] = FindFunction(QualityGroupGetter[Group], L"GameUserSettings");
            if (!UserSettingsDefault || !GetUserSettingsFunc || !QualityGetters[Group])
                return 3;
            struct { UObj* ReturnValue; } Get{};
            ProcessEvent(UserSettingsDefault, GetUserSettingsFunc, &Get);
            if (!Get.ReturnValue)
                return 3;
            struct { int32_t ReturnValue; } Quality{ -1 };
            ProcessEvent(Get.ReturnValue, QualityGetters[Group], &Quality);
            return Quality.ReturnValue < 0 ? 3 : Quality.ReturnValue > 4 ? 4 : Quality.ReturnValue;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { return 3; }
    }

    UObj* OptionIndexFunc = nullptr;
    bool b360Applied = false;
    ULONGLONG Next360Check = 0, Next360Reassert = 0;

    bool Is360Selected()
    {
        __try
        {
            auto Setting = FrameRateSetting;
            if (!Setting || !IsAlive(Setting, Setting->InternalIndex, SerialAt(Setting->InternalIndex)))
                return false;
            if (!OptionIndexFunc) OptionIndexFunc = FindFunction(L"GetDiscreteOptionIndex", L"FortSettingValueDiscrete");
            if (!OptionIndexFunc)
                return false;
            struct { int32_t ReturnValue; } Index{ -1 };
            ProcessEvent(Setting, OptionIndexFunc, &Index);
            wchar_t Value[24];
            return Index.ReturnValue >= 0 && OptionValueAt(Setting, Index.ReturnValue, Value) && MatchesOption(Value, 360.0);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }

    void ApplyFrameRate()
    {
        ULONGLONG Now = GetTickCount64();
        if (Now < Next360Check)
            return;
        Next360Check = Now + 1000;
        bool bWant = Is360Selected();
        if (bWant == b360Applied && (!bWant || Now < Next360Reassert))
            return;
        if (!FindConsoleFunction())
            return;
        bool bChanged = bWant != b360Applied;
        b360Applied = bWant;
        Next360Reassert = Now + 10000;
        if (bWant)
            RunConsoleCommand(L"t.MaxFPS 360", bChanged);
    }

    UObj* SkeletalMeshClass = nullptr;
    UObj* PawnClass = nullptr;
    UObj* SetForcedLODFunc = nullptr;
    int AppliedCharacterDetail = 0;

    struct FClassCache { UObj* Class[512]; bool bIs[512]; };
    FClassCache MeshClassCache{}, PawnClassCache{};

    bool IsClassCached(UObj* Class, UObj* Base, FClassCache& Cache)
    {
        size_t Slot = ((uintptr_t)Class >> 4) & 511;
        for (size_t Probe = 0; Probe < 512; Probe++, Slot = (Slot + 1) & 511)
        {
            if (Cache.Class[Slot] == Class)
                return Cache.bIs[Slot];
            if (!Cache.Class[Slot])
            {
                bool bIs = false;
                for (auto Struct = Class; Struct; Struct = *(UObj**)((uint8_t*)Struct + StructSuper))
                    if (Struct == Base) { bIs = true; break; }
                Cache.Class[Slot] = Class;
                Cache.bIs[Slot] = bIs;
                return bIs;
            }
        }
        for (auto Struct = Class; Struct; Struct = *(UObj**)((uint8_t*)Struct + StructSuper))
            if (Struct == Base)
                return true;
        return false;
    }
    ULONGLONG NextCharacterScan = 0;

    int32_t CharacterCursor = 0;
    int CharacterPassCount = 0;
    bool bCharacterResetPass = false;

    void ApplyCharacterDetail()
    {
        int Level = Tellurium::CustomSettings::Settings.CharacterDetail;
        if (Level != AppliedCharacterDetail)
        {
            bCharacterResetPass = Level == 0;
            AppliedCharacterDetail = Level;
            CharacterCursor = 0;
            CharacterPassCount = 0;
            Log("[Settings] character detail %d: forced LOD %d on character meshes", Level, Level == 0 ? 0 : Level + 1);
        }
        if (Level == 0 && !bCharacterResetPass)
            return;
        if (!SkeletalMeshClass) SkeletalMeshClass = FindClass(L"SkeletalMeshComponent");
        if (!PawnClass) PawnClass = FindClass(L"Pawn");
        if (!SetForcedLODFunc) SetForcedLODFunc = FindFunction(L"SetForcedLOD", L"SkinnedMeshComponent");
        if (!SkeletalMeshClass || !PawnClass || !SetForcedLODFunc)
            return;
        __try
        {
            int32_t Num = ObjectCount();
            if (CharacterCursor >= Num)
                CharacterCursor = 0;
            int32_t End = CharacterCursor + 10000 < Num ? CharacterCursor + 10000 : Num;
            for (int32_t i = CharacterCursor; i < End; i++)
            {
                auto Object = ObjectAt(i);
                if (!Object || !Object->Outer || !Object->Class || (Object->Flags & 0x30) )
                    continue;
                if (!IsClassCached(Object->Class, SkeletalMeshClass, MeshClassCache) || !Object->Outer->Class ||
                    !IsClassCached(Object->Outer->Class, PawnClass, PawnClassCache))
                    continue;
                struct { int32_t InNewForcedLOD; } Params{ Level == 0 ? 0 : Level + 1 };
                ProcessEvent(Object, SetForcedLODFunc, &Params);
            }
            CharacterCursor = End >= Num ? 0 : End;
            if (!CharacterCursor && bCharacterResetPass)
                bCharacterResetPass = false;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { CharacterCursor = 0; }
    }

    struct FGraphicsCommand { wchar_t Text[64]; int Group; };

    int GraphicsCommands(FGraphicsCommand (&Out)[24], bool (&Touched)[QualityGroupCount], bool bDefaults)
    {
        auto& S = Tellurium::CustomSettings::Settings;
        int Count = 0;
        auto Add = [&](int Group, const wchar_t* Format, double Value)
        {
            swprintf_s(Out[Count].Text, Format, Value);
            Out[Count].Group = Group;
            Count++;
            if (Group >= 0)
                Touched[Group] = true;
        };
        if (S.RenderDistance != 100) Add(QViewDistance, L"r.ViewDistanceScale %g", S.RenderDistance / 100.0);
        if (S.TextureBlur != 0) Add(-1, L"r.MipMapLODBias %g", S.TextureBlur);
        else if (bDefaults) Add(-1, L"r.MipMapLODBias %g", 0);
        if (S.MeshDetail != 100) Add(-1, L"r.StaticMeshLODDistanceScale %g", S.MeshDetail / 100.0);
        else if (bDefaults) Add(-1, L"r.StaticMeshLODDistanceScale %g", 1);
        if (S.CharacterDetail != 0) Add(-1, L"r.SkeletalMeshLODBias %g", S.CharacterDetail);
        else if (bDefaults) Add(-1, L"r.SkeletalMeshLODBias %g", 0);
        if (S.ShadowQuality == 1) Add(QShadow, L"r.ShadowQuality %g", 0);
        else if (S.ShadowQuality >= 2) Add(QShadow, L"r.Shadow.MaxResolution %g", 128 << (S.ShadowQuality - 2));
        if (S.EffectsQuality >= 1) Add(QEffects, L"sg.EffectsQuality %g", S.EffectsQuality - 1);
        if (S.FoliageDensity != 100)
        {
            Add(QFoliage, L"foliage.DensityScale %g", S.FoliageDensity / 100.0);
            Add(QFoliage, L"grass.densityscale %g", S.FoliageDensity / 100.0);
        }
        if (S.ParticleRate != 100) Add(-1, L"r.EmitterSpawnRateScale %g", S.ParticleRate / 100.0);
        else if (bDefaults) Add(-1, L"r.EmitterSpawnRateScale %g", 1);
        if (!S.bFog) Add(-1, L"r.Fog %g", 0);
        else if (bDefaults) Add(-1, L"r.Fog %g", 1);
        if (!S.bVolumetricFog) Add(QShadow, L"r.VolumetricFog %g", 0);
        if (!S.bAmbientOcclusion) Add(QPostProcess, L"r.AmbientOcclusionLevels %g", 0);
        if (!S.bBloom) Add(QPostProcess, L"r.BloomQuality %g", 0);
        if (!S.bMotionBlur) Add(QPostProcess, L"r.MotionBlurQuality %g", 0);
        if (!S.bDepthOfField) Add(QPostProcess, L"r.DepthOfFieldQuality %g", 0);
        if (!S.bLensFlares) Add(QPostProcess, L"r.LensFlareQuality %g", 0);
        if (!S.bReflections) Add(QPostProcess, L"r.SSR.Quality %g", 0);
        return Count;
    }

    long AppliedGraphicsVersion = 0;
    bool GroupsOverridden[QualityGroupCount]{};
    bool bAnyGraphicsSent = false;
    UObj* GraphicsWorld = nullptr;
    ULONGLONG GraphicsWorldSince = 0;
    ULONGLONG NextGraphicsReassert = 0;

    void ApplyGraphics()
    {
        ULONGLONG Now = GetTickCount64();
        long Version = GraphicsVersion;
        bool bChanged = Version != AppliedGraphicsVersion;

        auto CurrentWorld = World();
        if (CurrentWorld != GraphicsWorld)
        {
            GraphicsWorld = CurrentWorld;
            GraphicsWorldSince = Now;
            NextGraphicsReassert = Now + 3000;
        }
        bool bReassert = bAnyGraphicsSent && Now >= NextGraphicsReassert;
        if (!bChanged && !bReassert)
            return;
        if (!FindConsoleFunction())
            return;
        AppliedGraphicsVersion = Version;
        NextGraphicsReassert = Now + 20000;

        FGraphicsCommand Commands[24];
        bool Touched[QualityGroupCount]{};
        int Count = GraphicsCommands(Commands, Touched, bChanged && bAnyGraphicsSent);

        if (bChanged)
        {
            for (int Group = 0; Group < QualityGroupCount; Group++)
            {
                if (GroupsOverridden[Group])
                {
                    wchar_t Reset[64];
                    swprintf_s(Reset, L"%s %d", QualityGroupCommand[Group], GameQuality(Group));
                    RunConsoleCommand(Reset);
                }
                GroupsOverridden[Group] = Touched[Group];
            }
            NextPerformanceReassert = 0;
        }
        for (int i = 0; i < Count; i++)
            RunConsoleCommand(Commands[i].Text, bChanged);
        if (Count)
            bAnyGraphicsSent = true;
        if (bChanged)
            Log("[Settings] graphics: %d console settings", Count);
    }

    void SafeTickResolution()
    {
        __try
        {
            ULONGLONG Due = ResolutionAfter;
            bool bDue = Due && GetTickCount64() >= Due;
            bool bStartup = !bResolutionStarted;
            if (!bDue && !bStartup)
                return;
            bResolutionStarted = true;
            ResolutionAfter = 0;
            ApplyResolution();
        }
        __except (LogCrash(GetExceptionInformation(), "changing the resolution")) { ResolutionAfter = 0; }
    }

    struct FVec3 { float X, Y, Z; };

    bool Finite(float Value) { return Value == Value && Value > -1e6f && Value < 1e6f; }

    UObj* PendingInputFunction = nullptr;
    UObj* ConsumeInputFunction = nullptr;
    UObj* AddMoveInputFunction = nullptr;
    ULONGLONG NextMovementSearch = 0;
    ULONGLONG NextMovementLog = 0;

    void MovementLog(const char* Format, ...)
    {
        ULONGLONG Now = GetTickCount64();
        if (Now < NextMovementLog)
            return;
        NextMovementLog = Now + 300;
        char Buffer[320];
        va_list Args;
        va_start(Args, Format);
        vsprintf_s(Buffer, Format, Args);
        va_end(Args);
        Log("[Movement] %s", Buffer);
    }

    bool FindMovementFunctions()
    {
        if (PendingInputFunction && ConsumeInputFunction && AddMoveInputFunction)
            return true;
        ULONGLONG Now = GetTickCount64();
        if (Now < NextMovementSearch)
            return false;
        NextMovementSearch = Now + 5000;
        if (!PendingInputFunction)
            PendingInputFunction = FindFunction(L"GetPendingMovementInputVector", L"Pawn");
        if (!ConsumeInputFunction)
            ConsumeInputFunction = FindFunction(L"ConsumeMovementInputVector", L"Pawn");
        if (!AddMoveInputFunction)
            AddMoveInputFunction = FindFunction(L"AddMovementInput", L"Pawn");
        return PendingInputFunction && ConsumeInputFunction && AddMoveInputFunction;
    }

    constexpr uint32_t ControllerPawnOffset = 0x248;
    constexpr uint32_t ControllerRotationOffset = 0x280;

    FVec3 LastMovementAdd{};
    bool bHasLastMovementAdd = false;
    UObj* LastMovementPawn = nullptr;

    void ApplyMovementAngles()
    {
        auto& S = Tellurium::CustomSettings::Settings;
        if (!S.bUseCustomDiagonals)
            return;
        auto Player = (uint8_t*)LocalPlayer();
        UObj* Controller = Player ? *(UObj**)(Player + 0x30) : nullptr;
        if (!Controller || !Controller->VTable)
            return;
        UObj* Pawn = *(UObj**)((uint8_t*)Controller + ControllerPawnOffset);
        if (!Pawn || !Pawn->VTable)
        {
            bHasLastMovementAdd = false;
            LastMovementPawn = nullptr;
            return;
        }
        if (!FindMovementFunctions())
        {
            MovementLog("pawn %p but the movement functions are not resolved yet (pending %p, consume %p, add %p)",
                Pawn, PendingInputFunction, ConsumeInputFunction, AddMoveInputFunction);
            return;
        }
        if (Pawn != LastMovementPawn)
        {
            LastMovementPawn = Pawn;
            bHasLastMovementAdd = false;
            LastMovementAdd = {};
            MovementLog("following pawn %p (controller %p, yaw %.1f)", Pawn, Controller,
                *(float*)((uint8_t*)Controller + ControllerRotationOffset + 4));
        }

        float YawDegrees = *(float*)((uint8_t*)Controller + ControllerRotationOffset + 4);
        if (!Finite(YawDegrees))
            return;
        struct { FVec3 Value; } Pending{};
        ProcessEvent(Pawn, PendingInputFunction, &Pending);
        FVec3 Raw = Pending.Value;
        if (!Finite(Raw.X) || !Finite(Raw.Y) || !Finite(Raw.Z))
            return;

        if (bHasLastMovementAdd
            && fabsf(Raw.X - LastMovementAdd.X) < 0.001f
            && fabsf(Raw.Y - LastMovementAdd.Y) < 0.001f
            && fabsf(Raw.Z - LastMovementAdd.Z) < 0.001f)
            return;

        float Yaw = YawDegrees * 0.017453292f;
        float Sin = sinf(Yaw), Cos = cosf(Yaw);
        float Forward = Raw.X * Cos + Raw.Y * Sin;
        float Right = -Raw.X * Sin + Raw.Y * Cos;
        float Magnitude = sqrtf(Forward * Forward + Right * Right);
        if (Magnitude < 0.01f || fabsf(Right) < 0.01f)
        {
            MovementLog("left alone: forward %.3f, right %.3f (magnitude %.3f)", Forward, Right, Magnitude);
            return;
        }

        float Angle = Forward > 0.01f ? (float)S.ForwardDiagonalAngle
            : Forward < -0.01f ? (float)S.BackwardDiagonalAngle : (float)S.StrafeAngle;
        float Radians = Angle * 0.017453292f;
        float LocalForward = cosf(Radians);
        float LocalRight = (Right > 0.f ? 1.f : -1.f) * sinf(Radians);

        float Match = (LocalForward * Forward + LocalRight * Right) / Magnitude;
        if (Match > 0.999f)
        {
            MovementLog("already at %.1f degrees (match %.4f), no change", Angle, Match);
            bHasLastMovementAdd = false;
            LastMovementAdd = {};
            return;
        }

        float WorldX = Cos * LocalForward - Sin * LocalRight;
        float WorldY = Sin * LocalForward + Cos * LocalRight;
        float Length = sqrtf(WorldX * WorldX + WorldY * WorldY);
        if (!Finite(Length) || Length < 0.0001f)
            return;
        WorldX /= Length;
        WorldY /= Length;

        float Scale = Magnitude < 1.f ? Magnitude : 1.f;
        float Up = Raw.Z / Magnitude;
        struct { FVec3 Value; } Consumed{};
        ProcessEvent(Pawn, ConsumeInputFunction, &Consumed);
        struct { FVec3 WorldDirection; float ScaleValue; bool bForce; } Add{};
        Add.WorldDirection = { WorldX, WorldY, Up };
        Add.ScaleValue = Scale;
        Add.bForce = false;
        ProcessEvent(Pawn, AddMoveInputFunction, &Add);
        LastMovementAdd = { WorldX * Scale, WorldY * Scale, Up * Scale };
        bHasLastMovementAdd = true;
        MovementLog("angle %.1f: forward %.3f, right %.3f -> world (%.3f, %.3f), scale %.3f, match was %.4f",
            Angle, Forward, Right, WorldX, WorldY, Scale, Match);
    }

    bool IsOurWidget(UObj* Tab)
    {
        return bAddingTab || (Tab == OurContent && IsAlive(Tab, OurContentIndex, OurContentSerial));
    }

    void __fastcall FilterHook(UObj* Tab, void* FilterState)
    {
        if (!IsOurWidget(Tab))
        {
            if (SafeAttachRowsForFilter(Tab))
                Log("[Settings] the Mouse & Keyboard rows were added before a page built its list");
            OriginalFilter(Tab, FilterState);
            if (SafeAttachRowsForFilter(Tab))
                Log("[Settings] the Mouse & Keyboard rows were only added after a page built its list");
            return;
        }

        __try
        {
            auto Registry = *(UObj**)((uint8_t*)Tab + ShimRegistry);
            auto Collection = Registry ? FindShatterCollection(Registry) : nullptr;
            if (!Collection && Registry)
            {
                SafeBuild(Registry, LocalPlayer());
                Collection = FindShatterCollection(Registry);
            }
            if (Collection)
                At<void(*)(void*, UObj*)>(AddToFilterRva)(FilterState, Collection);
            else
                Log("[Settings] the Shatter tab opened but its settings weren't in the registry (registry %p)", Registry);
            SafeTickResolution();
            SafePatchGameSettings(GameSettingsRegistry);
        }
        __except (LogCrash(GetExceptionInformation(), "showing the Shatter tab")) {}
    }

    bool PatchShim(UObj* TabClass)
    {
        if (PatchedShimVTable)
            return true;
        auto Default = *(UObj**)((uint8_t*)TabClass + ClassDefaultObject);
        if (!Default)
            return false;
        void** VTable = Default->VTable;
        if (VTable[ShimCheckIndex] != At<void*>(ShimCheckRva))
        {
            Log("[Settings] the borrowed tab's vtable isn't the one we expect, no Shatter tab");
            return false;
        }
        OriginalFilter = (FilterFn)VTable[ShimFilterIndex];
        DWORD OldProtect;
        VirtualProtect(&VTable[ShimFilterIndex], sizeof(void*), PAGE_READWRITE, &OldProtect);
        VTable[ShimFilterIndex] = (void*)&FilterHook;
        VirtualProtect(&VTable[ShimFilterIndex], sizeof(void*), OldProtect, &OldProtect);
        PatchedShimVTable = VTable;
        return true;
    }

    UObj* IconTexture = nullptr;
    bool bIconFailed = false;

    bool WriteIconFile(wchar_t (&Path)[MAX_PATH])
    {
        wchar_t* Local = nullptr;
        if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &Local)))
            return false;
        swprintf_s(Path, L"%s\\Shatter", Local);
        CoTaskMemFree(Local);
        CreateDirectoryW(Path, nullptr);
        wcscat_s(Path, L"\\tab-icon.png");
        HANDLE File = CreateFileW(Path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (File == INVALID_HANDLE_VALUE)
            return GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES;
        DWORD Written = 0;
        WriteFile(File, TabIconPng, sizeof(TabIconPng), &Written, nullptr);
        CloseHandle(File);
        return Written == sizeof(TabIconPng);
    }

    UObj* LoadIconTexture(UObj* WorldContext)
    {
        if (IconTexture || bIconFailed)
            return IconTexture;
        bIconFailed = true;
        auto Import = FindFunction(L"ImportFileAsTexture2D", L"KismetRenderingLibrary");
        auto Library = FindObject(L"Default__KismetRenderingLibrary");
        wchar_t Path[MAX_PATH];
        if (!Import || !Library || !WriteIconFile(Path))
        {
            Log("[Settings] couldn't load the Shatter icon (import %p, library %p)", Import, Library);
            return nullptr;
        }
        struct { UObj* WorldContextObject; FStr Filename; UObj* ReturnValue; } Params{};
        Params.WorldContextObject = WorldContext;
        Params.Filename = MakeString(Path);
        ProcessEvent(Library, Import, &Params);
        if (Params.Filename.Data)
            Tellurium::Unreal::FMemory::Free(Params.Filename.Data);
        if (!Params.ReturnValue)
        {
            Log("[Settings] the game couldn't read the Shatter icon");
            return nullptr;
        }
        KeepAlive(Params.ReturnValue);
        IconTexture = Params.ReturnValue;
        bIconFailed = false;
        return IconTexture;
    }

    int32_t PropertyOffset(const wchar_t* StructName, const wchar_t* PropertyName)
    {
        __try
        {
            auto Struct = FindObject(StructName);
            for (auto Field = Struct ? *(uint8_t**)((uint8_t*)Struct + 0x50) : nullptr; Field; Field = *(uint8_t**)(Field + 0x20))
                if (NameIs(*(FName*)(Field + 0x28), PropertyName))
                    return *(int32_t*)(Field + 0x4C);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {}
        return -1;
    }

    bool MakeIconBrush(UObj* Menu, const uint8_t* Borrowed, uint8_t (&Icon)[BrushSize])
    {
        auto Texture = LoadIconTexture(Menu);
        static UObj* MakeBrush = FindFunction(L"MakeBrushFromTexture", L"WidgetBlueprintLibrary");
        if (!Texture || !MakeBrush)
            return false;

        static int32_t SizeOffset = PropertyOffset(L"SlateBrush", L"ImageSize");
        int32_t Width = 48, Height = 48;
        if (SizeOffset > 0 && SizeOffset + 8 <= (int32_t)BrushSize)
        {
            float W = *(float*)(Borrowed + SizeOffset), H = *(float*)(Borrowed + SizeOffset + 4);
            if (W >= 8 && W <= 512 && H >= 8 && H <= 512)
                Width = (int32_t)W, Height = (int32_t)H;
        }

        struct FParams { UObj* Texture; int32_t Width; int32_t Height; uint8_t ReturnValue[BrushSize]; };
        static_assert(offsetof(FParams, ReturnValue) == 0x10);
        FParams Params{};
        Params.Texture = Texture;
        Params.Width = Width;
        Params.Height = Height;
        *(void**)Params.ReturnValue = *(void* const*)Borrowed;
        ProcessEvent(WidgetLibrary, MakeBrush, &Params);
        memcpy(Icon, Params.ReturnValue, sizeof(Icon));
        Log("[Settings] made the Shatter tab icon (%dx%d, size offset %d)", Width, Height, SizeOffset);
        return true;
    }

    bool SafeMakeIconBrush(UObj* Menu, const uint8_t* Borrowed, uint8_t (&Icon)[BrushSize])
    {
        __try { return MakeIconBrush(Menu, Borrowed, Icon); }
        __except (LogCrash(GetExceptionInformation(), "making the Shatter tab icon")) { bIconFailed = true; return false; }
    }

    UObj* HandledMenu = nullptr;
    int32_t HandledMenuSerial = 0;

    constexpr uint32_t OptionsMenuBorders[] = { 0x528, 0x530 };
    constexpr uint32_t BorderBrush = 0x158;
    constexpr uint32_t ImageBrush = 0x108;
    constexpr float PinkR = 0.973f, PinkG = 0.056f, PinkB = 0.768f;

    struct FPinked { UObj* Widget; UObj* SetBrush; uint32_t BrushOffset; int32_t Index, Serial; uint8_t Original[BrushSize]; };
    FPinked Pinked[48]{};
    int PinkedCount = 0;
    bool bPink = false;
    bool bLoggedTree = false;

    void CleanBrush(uint8_t* Brush)
    {
        memset(Brush + 0x38, 0, 16);
        memset(Brush + 0x70, 0, 16);
        if (Brush[0x30] == 1)
            Brush[0x30] = 0;
    }

    void SetWidgetBrush(UObj* Widget, UObj* Func, const uint8_t* Brush)
    {
        alignas(8) uint8_t Params[BrushSize];
        memcpy(Params, Brush, BrushSize);
        ProcessEvent(Widget, Func, Params);
    }

    void RestorePink()
    {
        for (int i = 0; i < PinkedCount; i++)
        {
            auto& P = Pinked[i];
            if (P.Widget && IsAlive(P.Widget, P.Index, P.Serial))
                SetWidgetBrush(P.Widget, P.SetBrush, P.Original);
        }
        PinkedCount = 0;
        bPink = false;
    }

    void PinkWidget(UObj* Widget, UObj* Func, uint32_t BrushOffset)
    {
        if (!Widget || !Func || PinkedCount >= 48)
            return;
        for (int i = 0; i < PinkedCount; i++)
            if (Pinked[i].Widget == Widget)
                return;
        auto& P = Pinked[PinkedCount++];
        memcpy(P.Original, (uint8_t*)Widget + BrushOffset, BrushSize);
        CleanBrush(P.Original);
        if (auto Resource = *(UObj**)(P.Original + 0x48))
            KeepAlive(Resource);

        alignas(8) uint8_t Pink[BrushSize];
        memcpy(Pink, P.Original, BrushSize);
        float Alpha = Pink[0x30] == 0 ? *(float*)(Pink + 0x2C) : 1.f;
        *(float*)(Pink + 0x20) = PinkR, *(float*)(Pink + 0x24) = PinkG, *(float*)(Pink + 0x28) = PinkB;
        *(float*)(Pink + 0x2C) = Alpha;
        Pink[0x30] = 0;
        *(UObj**)(Pink + 0x48) = nullptr;
        *(FName*)(Pink + 0x50) = FName{};
        Pink[0x6C] = 3;
        Pink[0x6D] = 0;
        Pink[0x6F] = 0;
        Pink[0x80] &= ~2;
        memset(Pink + 0x10, 0, 16);

        P.Widget = Widget, P.SetBrush = Func, P.BrushOffset = BrushOffset;
        P.Index = Widget->InternalIndex, P.Serial = SerialAt(Widget->InternalIndex);
        SetWidgetBrush(Widget, Func, Pink);
    }

    bool IsPanelBackground(UObj* Widget, uint32_t BrushOffset)
    {
        auto Resource = *(UObj**)((uint8_t*)Widget + BrushOffset + 0x48);
        if (!Resource)
            return false;
        wchar_t Name[128];
        NameToString(Resource->Name, Name, 128);
        return wcsstr(Name, L"SettingsPanelBG") != nullptr;
    }

    int WalkCount = 0;
    void WalkWidgets(UObj* Widget, int Depth)
    {
        if (!Widget || Depth > 60 || ++WalkCount > 12000)
            return;
        if (IsA(Widget, BorderClass))
        {
            if (IsPanelBackground(Widget, BorderBrush))
                PinkWidget(Widget, SetBrushFunc, BorderBrush);
        }
        else if (IsA(Widget, ImageClass))
        {
            if (IsPanelBackground(Widget, ImageBrush))
                PinkWidget(Widget, ImageSetBrushFunc, ImageBrush);
        }
        if (IsA(Widget, UserWidgetClass))
        {
            auto Tree = *(uint8_t**)((uint8_t*)Widget + UserWidgetTree);
            if (Tree)
                WalkWidgets(*(UObj**)(Tree + TreeRoot), Depth + 1);
        }
        if (IsA(Widget, PanelClass))
        {
            auto& Slots = *(FTArray*)((uint8_t*)Widget + PanelSlots);
            for (int32_t i = 0; Slots.Data && i < Slots.Num && i < 200; i++)
            {
                auto Slot = ((uint8_t**)Slots.Data)[i];
                if (Slot)
                    WalkWidgets(*(UObj**)(Slot + SlotContent), Depth + 1);
            }
        }
    }

    UObj* RenamedContent = nullptr;

    void RenameTitles(UObj* Widget, int Depth)
    {
        if (!Widget || Depth > 60 || ++WalkCount > 12000)
            return;
        if (TextBlockClass && IsA(Widget, TextBlockClass) && GetTextFunc && SetTextFunc && TextToStringFunc && TextLibraryDefault)
        {
            struct { FText Text; } Got{};
            ProcessEvent(Widget, GetTextFunc, &Got);
            if (Got.Text.Data)
            {
                struct { FText In; FStr Result; } Convert{};
                *(FText*)&Convert.In = Got.Text;
                ProcessEvent(TextLibraryDefault, TextToStringFunc, &Convert);
                if (Convert.Result.Data && Convert.Result.Num > 0 && Convert.Result.Num < 128 &&
                    _wcsicmp(Convert.Result.Data, L"Video") == 0)
                {
                    auto Title = Text(L"Shatter", L"ShatterTabTitle");
                    struct { FText In; } Set{};
                    *(FText*)&Set.In = Title;
                    ProcessEvent(Widget, SetTextFunc, &Set);
                    Log("[Settings] the tab page now says Shatter instead of Video");
                }
                if (Convert.Result.Data)
                    Tellurium::Unreal::FMemory::Free(Convert.Result.Data);
            }
        }
        if (IsA(Widget, UserWidgetClass))
        {
            auto Tree = *(uint8_t**)((uint8_t*)Widget + UserWidgetTree);
            if (Tree)
                RenameTitles(*(UObj**)(Tree + TreeRoot), Depth + 1);
        }
        if (IsA(Widget, PanelClass))
        {
            auto& Slots = *(FTArray*)((uint8_t*)Widget + PanelSlots);
            for (int32_t i = 0; Slots.Data && i < Slots.Num && i < 200; i++)
            {
                auto Slot = ((uint8_t**)Slots.Data)[i];
                if (Slot)
                    RenameTitles(*(UObj**)(Slot + SlotContent), Depth + 1);
            }
        }
    }

    void SafeRenameTitles(UObj* Content)
    {
        __try
        {
            WalkCount = 0;
            RenameTitles(Content, 0);
        }
        __except (LogCrash(GetExceptionInformation(), "renaming the tab page title")) {}
    }

    void PinkMenuBorders(UObj* Menu)
    {
        for (uint32_t Offset : OptionsMenuBorders)
        {
            auto Widget = *(UObj**)((uint8_t*)Menu + Offset);
            if (!Widget)
                continue;
            if (BorderClass && IsA(Widget, BorderClass))
                PinkWidget(Widget, SetBrushFunc, BorderBrush);
            else if (ImageClass && IsA(Widget, ImageClass))
                PinkWidget(Widget, ImageSetBrushFunc, ImageBrush);
        }
    }

    void SafePinkMenuBorders(UObj* Menu)
    {
        __try { PinkMenuBorders(Menu); }
        __except (EXCEPTION_EXECUTE_HANDLER) { Log("[Settings] the options menu border offsets didn't work"); }
    }

    void UpdatePink(UObj* Menu)
    {
        static bool bLoggedClass = false;
        static UObj* CheckedClass = nullptr;
        static bool bClassOk = false;
        if (Menu->Class != CheckedClass)
        {
            CheckedClass = Menu->Class;
            bClassOk = NameIs(Menu->Class->Name, L"OptionsMenu_C");
        }
        if (!SetBrushFunc || !bClassOk)
        {
            if (!bLoggedClass)
                Log("[Settings] no pink background: %s", SetBrushFunc ? "the menu isn't OptionsMenu_C" : "Border.SetBrush not found");
            bLoggedClass = true;
            return;
        }
        bool bWant = false;
        if (bWant == bPink)
            return;
        if (!bWant)
        {
            RestorePink();
            return;
        }
        if (BorderClass && ImageClass && PanelClass && UserWidgetClass)
        {
            WalkCount = 0;
            SafePinkMenuBorders(Menu);
            WalkWidgets(Menu, 0);
            if (!bLoggedTree)
                Log("[Settings] pink background: %d of %d widgets in the settings menu", PinkedCount, WalkCount);
            bLoggedTree = true;
        }
        bPink = true;
    }

    void SafeUpdatePink(UObj* Menu)
    {
        __try { UpdatePink(Menu); }
        __except (LogCrash(GetExceptionInformation(), "colouring the menu background")) { SetBrushFunc = nullptr; }
    }

    void SafeTickPink()
    {
        __try
        {
            UObj* Menu = OurMenu;
            if (Menu && IsAlive(Menu, OurMenuIndex, OurMenuSerial))
                UpdatePink(Menu);
            else if (bPink)
                RestorePink();
        }
        __except (LogCrash(GetExceptionInformation(), "colouring the menu background")) { SetBrushFunc = nullptr; }
    }

    wchar_t TabLabels[16][64]{};
    int TabLabelCount = 0;
    UObj* HeaderMenu = nullptr;
    UObj* HeaderText = nullptr;
    int32_t HeaderTextIndex = 0, HeaderTextSerial = 0;
    ULONGLONG NextHeaderSearch = 0;
    bool bLoggedNoHeader = false;

    bool TextString(const FText& Value, wchar_t (&Out)[64])
    {
        struct { FText In; FStr Result; } Convert{};
        Convert.In = Value;
        ProcessEvent(TextLibraryDefault, TextToStringFunc, &Convert);
        bool bGot = Convert.Result.Data && Convert.Result.Num > 0 && Convert.Result.Num < 64;
        if (bGot)
            wcsncpy_s(Out, Convert.Result.Data, _TRUNCATE);
        if (Convert.Result.Data)
            Tellurium::Unreal::FMemory::Free(Convert.Result.Data);
        return bGot;
    }

    bool TextBlockString(UObj* Widget, wchar_t (&Out)[64])
    {
        struct { FText Text; } Got{};
        ProcessEvent(Widget, GetTextFunc, &Got);
        return Got.Text.Data && TextString(Got.Text, Out);
    }

    bool IsTabLabel(const wchar_t* Value)
    {
        for (int i = 0; i < TabLabelCount; i++)
            if (_wcsicmp(TabLabels[i], Value) == 0)
                return true;
        return false;
    }

    UObj* FindHeader(UObj* Widget, UObj* TabList, UObj* Switcher, int Depth)
    {
        if (!Widget || Widget == TabList || Widget == Switcher || Depth > 60 || ++WalkCount > 4000)
            return nullptr;
        if (IsA(Widget, TextBlockClass))
        {
            wchar_t Value[64];
            return TextBlockString(Widget, Value) && IsTabLabel(Value) ? Widget : nullptr;
        }
        if (IsA(Widget, UserWidgetClass))
        {
            auto Tree = *(uint8_t**)((uint8_t*)Widget + UserWidgetTree);
            if (Tree)
                if (auto Found = FindHeader(*(UObj**)(Tree + TreeRoot), TabList, Switcher, Depth + 1))
                    return Found;
        }
        if (IsA(Widget, PanelClass))
        {
            auto& Slots = *(FTArray*)((uint8_t*)Widget + PanelSlots);
            for (int32_t i = 0; Slots.Data && i < Slots.Num && i < 200; i++)
            {
                auto Slot = ((uint8_t**)Slots.Data)[i];
                if (Slot)
                    if (auto Found = FindHeader(*(UObj**)(Slot + SlotContent), TabList, Switcher, Depth + 1))
                        return Found;
            }
        }
        return nullptr;
    }

    void TickHeader()
    {
        if (!TextBlockClass || !GetTextFunc || !SetTextFunc || !TextToStringFunc || !TextLibraryDefault ||
            !Tellurium::SettingsTab::IsShatterTabShown())
            return;
        UObj* Menu = OurMenu;
        auto TabList = *(UObj**)((uint8_t*)Menu + MenuTabList);
        auto Switcher = *(UObj**)((uint8_t*)Menu + MenuSwitcher);
        if (!TabList || !Switcher)
            return;
        if (Menu != HeaderMenu)
        {
            HeaderMenu = Menu;
            HeaderText = nullptr;
            TabLabelCount = 0;
            auto& Infos = *(FTArray*)((uint8_t*)TabList + TabListPreregistered);
            for (int32_t i = 0; Infos.Data && i < Infos.Num && TabLabelCount < 16; i++)
                if (TextString(*(FText*)((uint8_t*)Infos.Data + i * TabInfoSize + TabInfoLabel), TabLabels[TabLabelCount]))
                    TabLabelCount++;
            static const wchar_t* GameTabs[] = { L"Video", L"Game", L"Game UI", L"Mouse and Keyboard", L"Keyboard Controls",
                L"Controller", L"Controller Options", L"Audio", L"Accessibility", L"Account and Privacy", L"Input", L"Touch" };
            for (auto Name : GameTabs)
                if (TabLabelCount < 16 && !IsTabLabel(Name))
                    wcscpy_s(TabLabels[TabLabelCount++], Name);
        }
        if (!HeaderText || !IsAlive(HeaderText, HeaderTextIndex, HeaderTextSerial))
        {
            HeaderText = nullptr;
            ULONGLONG Now = GetTickCount64();
            if (Now < NextHeaderSearch)
                return;
            NextHeaderSearch = Now + 1000;
            WalkCount = 0;
            auto Found = FindHeader(Menu, TabList, Switcher, 0);
            if (!Found)
            {
                if (!bLoggedNoHeader)
                    bLoggedNoHeader = true, Log("[Settings] no header text naming a tab (%d tab names), the header is left as is", TabLabelCount);
                return;
            }
            HeaderText = Found;
            HeaderTextIndex = Found->InternalIndex;
            HeaderTextSerial = SerialAt(Found->InternalIndex);
        }
        wchar_t Value[64];
        if (!TextBlockString(HeaderText, Value) || !IsTabLabel(Value))
            return;
        struct { FText In; } Set{ Text(L"Shatter", L"ShatterTabTitle") };
        ProcessEvent(HeaderText, SetTextFunc, &Set);
        Log("[Settings] the menu header now says Shatter instead of %ls", Value);
    }

    void SafeTickHeader()
    {
        __try { TickHeader(); }
        __except (LogCrash(GetExceptionInformation(), "renaming the menu header")) { TextToStringFunc = nullptr; }
    }

    bool HasOurTab(UObj* TabList)
    {
        struct { FName TabNameID; UObj* ReturnValue; } Params{ TabName, nullptr };
        ProcessEvent(TabList, GetTabButtonFunc, &Params);
        return Params.ReturnValue != nullptr;
    }

    bool bGaveUp = false;
    bool GiveUp() { bGaveUp = true; return true; }

    constexpr uint32_t TabListRegistered = 0x2B8;
    constexpr uint32_t RegisteredElementSize = 0x28;

    template <typename F>
    void ForEachRegisteredTab(UObj* TabList, F&& Visit)
    {
        auto Map = (uint8_t*)TabList + TabListRegistered;
        auto& Elements = *(FTArray*)Map;
        auto Secondary = *(uint32_t**)(Map + 0x20);
        auto Bits = Secondary ? Secondary : (uint32_t*)(Map + 0x10);
        int32_t NumBits = *(int32_t*)(Map + 0x28);
        for (int32_t i = 0; i < Elements.Num && i < NumBits; i++)
        {
            if (!(Bits[i / 32] & (1u << (i % 32))))
                continue;
            auto Element = (uint8_t*)Elements.Data + i * RegisteredElementSize;
            Visit(*(FName*)Element, *(UObj**)(Element + 0x10), *(UObj**)(Element + 0x18));
        }
    }

    int32_t LastLoggedPre = -1, LastLoggedRegistered = -1;
    UObj* LastLoggedMenu = nullptr;

    bool AddTab(UObj* Menu)
    {
        auto TabList = *(UObj**)((uint8_t*)Menu + MenuTabList);
        auto Switcher = *(UObj**)((uint8_t*)Menu + MenuSwitcher);
        if (!TabList || !Switcher)
        {
            if (Menu != LastLoggedMenu)
                Log("[Settings] options menu %p has no tab list (%p) or switcher (%p) yet", Menu, TabList, Switcher);
            LastLoggedMenu = Menu, LastLoggedPre = -1, LastLoggedRegistered = -1;
            return false;
        }

        auto& Infos = *(FTArray*)((uint8_t*)TabList + TabListPreregistered);
        UObj* ContentClass = nullptr;
        UObj* ButtonType = nullptr;
        const uint8_t* BorrowedLabel = nullptr;
        for (int32_t i = 0; Infos.Data && i < Infos.Num && !ContentClass; i++)
        {
            auto Info = (uint8_t*)Infos.Data + i * TabInfoSize;
            auto Content = *(UObj**)(Info + TabInfoCreatedContent);
            if (Content && IsA(Content, ShimClass) && *(UObj**)(Info + TabInfoButtonType))
            {
                ContentClass = Content->Class;
                ButtonType = *(UObj**)(Info + TabInfoButtonType);
                BorrowedLabel = Info + TabInfoLabel;
            }
        }
        int32_t Registered = 0;
        bool bOurs = false;
        ForEachRegisteredTab(TabList, [&](FName Key, UObj* Button, UObj* Content)
        {
            Registered++;
            bOurs |= Key.Index == TabName.Index && Key.Number == TabName.Number;
            if (!ContentClass && Button && Content && IsA(Content, ShimClass))
            {
                ContentClass = Content->Class;
                ButtonType = Button->Class;
            }
        });

        if (bOurs)
            return true;
        if (Menu != LastLoggedMenu)
        {
            Log("[Settings] options menu %p: %d preregistered tabs, %d registered, settings tab to borrow: %s",
                Menu, Infos.Num, Registered, ContentClass ? "yes" : "not yet");
            LastLoggedMenu = Menu, LastLoggedPre = Infos.Num, LastLoggedRegistered = Registered;
        }
        if (Registered == 0)
            return false;
        if (!ContentClass)
            return false;
        if (!PatchShim(ContentClass))
            return GiveUp();

        auto Player = (uint8_t*)LocalPlayer();
        auto OwningPlayer = Player ? *(UObj**)(Player + 0x30) : nullptr;

        UObj* Content = nullptr;
        if (OurMenu == Menu && IsAlive(Menu, OurMenuIndex, OurMenuSerial) && OurContent &&
            IsAlive(OurContent, OurContentIndex, OurContentSerial))
            Content = OurContent;
        else
        {
            struct { UObj* WorldContextObject; UObj* WidgetType; UObj* OwningPlayer; UObj* ReturnValue; } Create{};
            Create.WorldContextObject = Menu;
            Create.WidgetType = ContentClass;
            Create.OwningPlayer = OwningPlayer;
            bAddingTab = true;
            ProcessEvent(WidgetLibrary, CreateWidgetFunc, &Create);
            bAddingTab = false;
            Content = Create.ReturnValue;
            if (!Content)
            {
                Log("[Settings] couldn't create the Shatter tab's page");
                return GiveUp();
            }
            OurContentIndex = Content->InternalIndex;
            OurContentSerial = SerialAt(Content->InternalIndex);
            OurContent = Content;
        }

        struct { UObj* Content; bool ReturnValue; } Has{ Content, false };
        ProcessEvent(Switcher, HasChildFunc, &Has);
        if (!Has.ReturnValue)
        {
            struct { UObj* Content; UObj* ReturnValue; } Add{ Content, nullptr };
            ProcessEvent(Switcher, AddChildFunc, &Add);
        }

        if (Content != RenamedContent)
        {
            RenamedContent = Content;
            SafeRenameTitles(Content);
        }

        struct FRegisterParams
        {
            FName TabNameID;
            UObj* TabButtonType;
            uint8_t LabelInfo[LabelInfoSize];
            UObj* ContentWidget;
            bool ReturnValue;
            uint8_t Pad[7];
        };
        static_assert(offsetof(FRegisterParams, LabelInfo) == 0x10 && offsetof(FRegisterParams, ContentWidget) == 0xB0 && sizeof(FRegisterParams) == 0xC0);
        FRegisterParams Params{};
        Params.TabNameID = TabName;
        Params.TabButtonType = ButtonType;
        if (BorrowedLabel)
            memcpy(Params.LabelInfo, BorrowedLabel, LabelInfoSize);
        *(FText*)Params.LabelInfo = Text(L"Shatter", L"ShatterTab_Name");
        uint8_t Icon[BrushSize];
        if (SafeMakeIconBrush(Menu, Params.LabelInfo + LabelIcon, Icon))
        {
            memcpy(Params.LabelInfo + LabelIcon, Icon, BrushSize);
        }
        Params.ContentWidget = Content;
        ProcessEvent(TabList, RegisterFortTabFunc, &Params);

        OurMenuIndex = Menu->InternalIndex;
        OurMenuSerial = SerialAt(Menu->InternalIndex);
        OurMenu = Menu;
        FrameRateSetting = nullptr;
        GameSettingsScans = 0;
        Log("[Settings] added the Shatter tab (registered: %d)", Params.ReturnValue);
        SafeUpdatePink(Menu);
        return true;
    }

    bool SafeAddTab(UObj* Menu)
    {
        __try { return AddTab(Menu); }
        __except (LogCrash(GetExceptionInformation(), "adding the Shatter tab"))
        {
            bAddingTab = false;
            return GiveUp();
        }
    }

    using ProcessEventFn = void(__fastcall*)(UObj*, UObj*, void*);
    ProcessEventFn OriginalMenuProcessEvent = nullptr;
    bool bInMenuHook = false;

    void __fastcall MenuProcessEventHook(UObj* Object, UObj* Function, void* Params)
    {
        OriginalMenuProcessEvent(Object, Function, Params);
        if (bAddingTab || bInMenuHook || !IsA(Object, OptionsMenuClass))
            return;
        bInMenuHook = true;
        if (!(Object == HandledMenu && SerialAt(Object->InternalIndex) == HandledMenuSerial))
        {
            if (TabName.Index == 0)
                TabName = MakeName(L"ShatterTab");
            bGaveUp = false;
            SafeAddTab(Object);
            if (bGaveUp)
            {
                HandledMenu = Object;
                HandledMenuSerial = SerialAt(Object->InternalIndex);
            }
        }
        SafeTickResolution();
        SafePatchGameSettings(GameSettingsRegistry);
        bInMenuHook = false;
    }

    bool PatchSlot(UObj* Class, int Index, uint64_t ExpectedRva, void* Hook, void** Original, const char* What)
    {
        UObj* Default = nullptr;
        for (int Try = 0; Try < 120 && !(Default = *(UObj**)((uint8_t*)Class + ClassDefaultObject)); Try++)
            Sleep(1000);
        if (!Default)
        {
            Log("[Settings] the %s has no default object, no Shatter tab", What);
            return false;
        }
        void** VTable = Default->VTable;
        if (ExpectedRva && VTable[Index] != At<void*>(ExpectedRva))
        {
            Log("[Settings] the %s's vtable isn't the one we expect, no Shatter tab", What);
            return false;
        }
        *Original = VTable[Index];
        DWORD OldProtect;
        VirtualProtect(&VTable[Index], sizeof(void*), PAGE_READWRITE, &OldProtect);
        VTable[Index] = Hook;
        VirtualProtect(&VTable[Index], sizeof(void*), OldProtect, &OldProtect);
        return true;
    }

    DWORD WINAPI SettingsThread(LPVOID)
    {
        Log("[Settings] starting (12.41)");
        CreateThread(0, 0, SaveThread, 0, 0, 0);
        while (!EnsureClasses())
            Sleep(1000);
        FillVTables();

        if (!PatchSlot(RegistryClass, OnInitializeIndex, OnInitializeRva, (void*)&OnInitializeHook, (void**)&OriginalOnInitialize, "settings registry"))
            return 0;
        if (!PatchSlot(OptionsMenuClass, ProcessEventIndex, 0, (void*)&MenuProcessEventHook, (void**)&OriginalMenuProcessEvent, "settings menu"))
            return 0;
        Log("[Settings] watching the settings menu (12.41)");
        return 0;
    }
}

namespace
{
    HWND SubclassedWindow = nullptr;

    LRESULT CALLBACK GameWndProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
    {
        bool bClose = Message == WM_CLOSE || (Message == WM_SYSCOMMAND && (WParam & 0xFFF0) == SC_CLOSE) ||
            (Message == WM_NCLBUTTONUP && WParam == HTCLOSE);
        if (bClose)
        {
            Engine1241::Log("[Window] closed from the window, ending the game");
            Tellurium::CustomSettings::Save();
            TerminateProcess(GetCurrentProcess(), 0);
        }
        auto Original = (WNDPROC)GetPropW(Window, L"ShatterOriginalWndProc");
        if (!Original || Original == GameWndProc)
            return DefWindowProcW(Window, Message, WParam, LParam);
        return CallWindowProcW(Original, Window, Message, WParam, LParam);
    }

    BOOL CALLBACK FindGameWindow(HWND Window, LPARAM Out)
    {
        DWORD Pid = 0;
        GetWindowThreadProcessId(Window, &Pid);
        if (Pid != GetCurrentProcessId() || !IsWindowVisible(Window))
            return TRUE;
        wchar_t Class[64] = L"";
        GetClassNameW(Window, Class, 64);
        if (wcscmp(Class, L"UnrealWindow") != 0)
            return TRUE;
        *(HWND*)Out = Window;
        return FALSE;
    }

    DWORD WINAPI WindowCloseThread(LPVOID)
    {
        while (true)
        {
            Sleep(1000);
            HWND Window = nullptr;
            EnumWindows(FindGameWindow, (LPARAM)&Window);
            if (!Window || Window == SubclassedWindow || GetPropW(Window, L"ShatterOriginalWndProc"))
                continue;
            auto Previous = (WNDPROC)GetWindowLongPtrW(Window, GWLP_WNDPROC);
            if (Previous == GameWndProc)
                continue;
            if (!Previous || !SetPropW(Window, L"ShatterOriginalWndProc", (HANDLE)Previous))
                continue;
            SetWindowLongPtrW(Window, GWLP_WNDPROC, (LONG_PTR)GameWndProc);
            SubclassedWindow = Window;
            Engine1241::Log("[Window] the X button and Alt+F4 close the game again");
        }
        return 0;
    }
}

void Tellurium::SettingsTab::Start()
{
    if (!IsSupported())
        return;
    CreateThread(0, 0, SettingsThread, 0, 0, 0);
    CreateThread(0, 0, WindowCloseThread, 0, 0, 0);
}

void Tellurium::SettingsTab::GameThreadTick()
{
    static ULONGLONG NextHeader = 0;
    ULONGLONG Now = GetTickCount64();
    if (bClassesReady && Now >= NextHeader)
    {
        NextHeader = Now + 100;
        SafeTickHeader();
    }
    if (bDiagonalsChanged)
    {
        __try { RefreshAngleRows(); }
        __except (LogCrash(GetExceptionInformation(), "showing or hiding the diagonal angle rows")) {}
    }
    static ULONGLONG Next = 0;
    if (Now < Next)
        return;
    Next = Now + 50;
    if (!bClassesReady || !SetBrushFunc)
        return;
    SafeTickPink();
}

void Tellurium::SettingsTab::MovementTick()
{
    static volatile LONG Busy = 0;
    if (InterlockedCompareExchange(&Busy, 1, 0) != 0)
        return;
    __try { SyncQualityRow(); ApplyPerformance(); ApplyGraphics(); ReassertResolution(); ApplyFrameRate(); ApplyCharacterDetail(); }
    __except (LogCrash(GetExceptionInformation(), "applying the movement angles")) {}
    InterlockedExchange(&Busy, 0);
}

bool Tellurium::SettingsTab::IsShatterTabShown()
{
    __try
    {
        UObj* Menu = OurMenu;
        UObj* Content = OurContent;
        if (!Menu || !Content || !IsAlive(Menu, OurMenuIndex, OurMenuSerial) || !IsAlive(Content, OurContentIndex, OurContentSerial))
            return false;
        if (!*((uint8_t*)Menu + ActivatableIsActive))
            return false;
        auto Switcher = *(uint8_t**)((uint8_t*)Menu + MenuSwitcher);
        if (!Switcher)
            return false;
        auto& Slots = *(FTArray*)(Switcher + PanelSlots);
        int32_t Active = *(int32_t*)(Switcher + SwitcherActiveIndex);
        if (Active < 0 || Active >= Slots.Num || !Slots.Data)
            return false;
        auto Slot = ((uint8_t**)Slots.Data)[Active];
        return Slot && *(UObj**)(Slot + SlotContent) == Content;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
