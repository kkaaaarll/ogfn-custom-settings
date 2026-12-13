#include "pch.h"
#include "Engine1241.h"
#include "Unreal.h"
#include "Options.h"
#include <shlobj.h>
#include <cstdio>
#include <cstdarg>
#include <cwchar>

namespace
{
    constexpr uint64_t GObjectsRva = 0x8067DF0;
    constexpr uint64_t AppendStringRva = 0x2C1DEA0;
    constexpr uint64_t GWorldRva = 0x8158708;
    constexpr uint32_t WorldOwningGameInstance = 0x188;
    constexpr uint32_t GameInstanceLocalPlayers = 0x38;

    Engine1241::UObj* StringToNameFunc = nullptr;
    Engine1241::UObj* KismetStringDefault = nullptr;

    uint8_t* ItemAt(int32_t Index)
    {
        auto Chunks = *(uint8_t***)(Engine1241::Base + GObjectsRva);
        auto Chunk = Chunks ? Chunks[Index / 0x10000] : nullptr;
        return Chunk ? Chunk + (Index % 0x10000) * 24 : nullptr;
    }

    struct FKnownName { wchar_t Text[128]; Engine1241::FName Name; };
    constexpr int KnownNameCapacity = 1024;
    FKnownName KnownNames[KnownNameCapacity];
    volatile long KnownNameCount = 0;
    SRWLOCK KnownNameLock = SRWLOCK_INIT;

    bool FindKnownName(const wchar_t* Text, Engine1241::FName& Out)
    {
        bool bFound = false;
        AcquireSRWLockShared(&KnownNameLock);
        for (long i = 0; i < KnownNameCount && !bFound; i++)
            if (wcscmp(KnownNames[i].Text, Text) == 0)
                Out = KnownNames[i].Name, bFound = true;
        ReleaseSRWLockShared(&KnownNameLock);
        return bFound;
    }

    void RememberName(const wchar_t* Text, Engine1241::FName Name)
    {
        if (wcslen(Text) >= 128)
            return;
        Engine1241::FName Existing;
        if (FindKnownName(Text, Existing))
            return;
        AcquireSRWLockExclusive(&KnownNameLock);
        if (KnownNameCount < KnownNameCapacity)
        {
            wcscpy_s(KnownNames[KnownNameCount].Text, Text);
            KnownNames[KnownNameCount].Name = Name;
            KnownNameCount++;
        }
        ReleaseSRWLockExclusive(&KnownNameLock);
    }

    struct FNameMatch
    {
        const wchar_t* Text;
        Engine1241::FName Name{};
        bool bKnown;

        explicit FNameMatch(const wchar_t* InText) : Text(InText), bKnown(FindKnownName(InText, Name)) {}
        bool Is(Engine1241::FName Other) const
        {
            return bKnown ? Other.Index == Name.Index && Other.Number == Name.Number : Engine1241::NameIs(Other, Text);
        }
        void Matched(Engine1241::FName Other)
        {
            if (!bKnown)
                RememberName(Text, Other), Name = Other, bKnown = true;
        }
    };

    SRWLOCK LogLock = SRWLOCK_INIT;
    char* LogQueue = nullptr;
    size_t LogQueueUsed = 0;
    constexpr size_t LogQueueCapacity = 256 * 1024;
    HANDLE LogEvent = nullptr;
    wchar_t LogPath[MAX_PATH] = L"";

    DWORD WINAPI LogThread(LPVOID)
    {
        char* Batch = (char*)malloc(LogQueueCapacity);
        for (;;)
        {
            WaitForSingleObject(LogEvent, 1000);
            AcquireSRWLockExclusive(&LogLock);
            size_t Size = LogQueueUsed;
            if (Size && Batch)
                memcpy(Batch, LogQueue, Size);
            LogQueueUsed = 0;
            ReleaseSRWLockExclusive(&LogLock);
            if (!Size || !Batch)
                continue;
            FILE* File = nullptr;
            if (_wfopen_s(&File, LogPath, L"ab") == 0 && File)
            {
                fwrite(Batch, 1, Size, File);
                fclose(File);
            }
        }
        return 0;
    }

    bool StartLogWriter()
    {
        static volatile long State = 0;
        if (State == 2)
            return true;
        if (State == 3)
            return false;
        if (InterlockedCompareExchange(&State, 1, 0) != 0)
        {
            while (State == 1)
                Sleep(0);
            return State == 2;
        }
        wchar_t* Local = nullptr;
        bool bOk = SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &Local));
        if (bOk)
        {
            swprintf_s(LogPath, L"%s\\Shatter", Local);
            CoTaskMemFree(Local);
            CreateDirectoryW(LogPath, nullptr);
            wcscat_s(LogPath, L"\\client.log");
            LogQueue = (char*)malloc(LogQueueCapacity);
            LogEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
            bOk = LogQueue && LogEvent && CreateThread(0, 0, LogThread, 0, 0, 0);
        }
        InterlockedExchange(&State, bOk ? 2 : 3);
        return bOk;
    }
}

uint64_t Engine1241::Base = 0;

bool Engine1241::IsSupported()
{
    Base = (uint64_t)GetModuleHandleW(nullptr);
    auto Dos = (IMAGE_DOS_HEADER*)Base;
    auto Nt = (IMAGE_NT_HEADERS64*)(Base + Dos->e_lfanew);
    return Nt->FileHeader.TimeDateStamp == ExeTimeDateStamp;
}

int32_t Engine1241::ObjectCount()
{
    return *(int32_t*)(Base + GObjectsRva + 0x14);
}

Engine1241::UObj* Engine1241::ObjectAt(int32_t Index)
{
    auto Item = ItemAt(Index);
    return Item ? *(UObj**)Item : nullptr;
}

int32_t Engine1241::SerialAt(int32_t Index)
{
    auto Item = ItemAt(Index);
    return Item ? *(int32_t*)(Item + 0x10) : 0;
}

void Engine1241::KeepAlive(UObj* Object)
{
    auto Item = Object ? ItemAt(Object->InternalIndex) : nullptr;
    if (Item)
        InterlockedOr((volatile long*)(Item + 8), 1 << 30);
}

bool Engine1241::NameIs(FName Name, const wchar_t* Text)
{
    FStr Out{};
    ((void(*)(FName*, FStr*))(Base + AppendStringRva))(&Name, &Out);
    bool bSame = Out.Data && wcscmp(Out.Data, Text) == 0;
    if (Out.Data)
        Tellurium::Unreal::FMemory::Free(Out.Data);
    return bSame;
}

void Engine1241::NameToString(FName Name, wchar_t* Out, size_t Count)
{
    FStr Text{};
    ((void(*)(FName*, FStr*))(Base + AppendStringRva))(&Name, &Text);
    wcsncpy_s(Out, Count, Text.Data ? Text.Data : L"", _TRUNCATE);
    if (Text.Data)
        Tellurium::Unreal::FMemory::Free(Text.Data);
}

bool Engine1241::IsA(UObj* Object, UObj* Class)
{
    if (!Object || !Class)
        return false;
    for (auto Struct = Object->Class; Struct; Struct = *(UObj**)((uint8_t*)Struct + StructSuper))
        if (Struct == Class)
            return true;
    return false;
}

namespace
{
    Engine1241::UObj* SafeFindObject(FNameMatch& Name)
    {
        __try
        {
            int32_t Num = Engine1241::ObjectCount();
            for (int32_t i = 0; i < Num; i++)
            {
                auto Object = Engine1241::ObjectAt(i);
                if (Object && Name.Is(Object->Name))
                {
                    Name.Matched(Object->Name);
                    return Object;
                }
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {}
        return nullptr;
    }

    Engine1241::UObj* SafeFindPair(FNameMatch& Name, FNameMatch& Other, bool bOuter)
    {
        __try
        {
            int32_t Num = Engine1241::ObjectCount();
            for (int32_t i = 0; i < Num; i++)
            {
                auto Object = Engine1241::ObjectAt(i);
                auto Related = Object ? (bOuter ? Object->Outer : Object->Class) : nullptr;
                if (Related && Name.Is(Object->Name) && Other.Is(Related->Name))
                {
                    Name.Matched(Object->Name);
                    Other.Matched(Related->Name);
                    return Object;
                }
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {}
        return nullptr;
    }
}

Engine1241::UObj* Engine1241::FindObject(const wchar_t* Name)
{
    FNameMatch Match(Name);
    return SafeFindObject(Match);
}

Engine1241::UObj* Engine1241::FindClass(const wchar_t* Name)
{
    FNameMatch Match(Name), ClassClass(L"Class");
    return SafeFindPair(Match, ClassClass, false);
}

Engine1241::UObj* Engine1241::FindBlueprintClass(const wchar_t* Name)
{
    FNameMatch Match(Name), ClassClass(L"BlueprintGeneratedClass");
    return SafeFindPair(Match, ClassClass, false);
}

Engine1241::UObj* Engine1241::FindFunction(const wchar_t* Name, const wchar_t* OuterName)
{
    FNameMatch Match(Name), Outer(OuterName);
    return SafeFindPair(Match, Outer, true);
}

void Engine1241::ProcessEvent(UObj* Object, UObj* Function, void* Params)
{
    ((void(*)(UObj*, UObj*, void*))Object->VTable[ProcessEventIndex])(Object, Function, Params);
}

Engine1241::FStr Engine1241::MakeString(const wchar_t* Text)
{
    FStr Out{};
    auto Length = (int32_t)wcslen(Text) + 1;
    Out.Data = Tellurium::Unreal::FMemory::Malloc<wchar_t>(Length * sizeof(wchar_t), alignof(wchar_t));
    if (Out.Data)
    {
        memcpy(Out.Data, Text, Length * sizeof(wchar_t));
        Out.Num = Out.Max = Length;
    }
    return Out;
}

bool Engine1241::FindEngineObjects()
{
    if (!StringToNameFunc)
        StringToNameFunc = FindFunction(L"Conv_StringToName", L"KismetStringLibrary");
    if (!KismetStringDefault)
        KismetStringDefault = FindObject(L"Default__KismetStringLibrary");
    return StringToNameFunc && KismetStringDefault;
}

Engine1241::FName Engine1241::MakeName(const wchar_t* Text)
{
    struct { FStr InString; FName ReturnValue; } Params{};
    Params.InString = MakeString(Text);
    ProcessEvent(KismetStringDefault, StringToNameFunc, &Params);
    if (Params.InString.Data)
        Tellurium::Unreal::FMemory::Free(Params.InString.Data);
    return Params.ReturnValue;
}

Engine1241::UObj* Engine1241::World()
{
    return *(UObj**)(Base + GWorldRva);
}

Engine1241::UObj* Engine1241::LocalPlayer()
{
    __try
    {
        auto World = (uint8_t*)Engine1241::World();
        auto GameInstance = World ? *(uint8_t**)(World + WorldOwningGameInstance) : nullptr;
        if (!GameInstance)
            return nullptr;
        auto& LocalPlayers = *(FStr*)(GameInstance + GameInstanceLocalPlayers);
        return LocalPlayers.Num > 0 && LocalPlayers.Data ? *(UObj**)LocalPlayers.Data : nullptr;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}

void Engine1241::Log(const char* Format, ...)
{
    char Line[1024];
    SYSTEMTIME Time;
    GetLocalTime(&Time);
    int Length = snprintf(Line, sizeof(Line), "[%02d:%02d:%02d] ", Time.wHour, Time.wMinute, Time.wSecond);
    va_list Args;
    va_start(Args, Format);
    vsnprintf(Line + Length, sizeof(Line) - Length, Format, Args);
    va_end(Args);

    if (Console)
        printf("%s\n", Line);

    if (!StartLogWriter())
        return;
    size_t Size = strlen(Line);
    AcquireSRWLockExclusive(&LogLock);
    if (LogQueueUsed + Size + 2 <= LogQueueCapacity)
    {
        memcpy(LogQueue + LogQueueUsed, Line, Size);
        LogQueue[LogQueueUsed + Size] = '\r';
        LogQueue[LogQueueUsed + Size + 1] = '\n';
        LogQueueUsed += Size + 2;
    }
    ReleaseSRWLockExclusive(&LogLock);
    SetEvent(LogEvent);
}
