#include "pch.h"
#include "CustomSettings.h"
#include <shlobj.h>
#include <cstdio>

namespace Tellurium
{
    namespace CustomSettings
    {
        FSettings Settings;
        volatile long SettingsVersion = 1;

        namespace
        {
            bool SettingsPath(wchar_t (&Out)[MAX_PATH])
            {
                wchar_t* Local = nullptr;
                if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &Local)))
                    return false;
                swprintf_s(Out, L"%s\\Shatter", Local);
                CoTaskMemFree(Local);
                CreateDirectoryW(Out, nullptr);
                wcscat_s(Out, L"\\client.ini");
                return true;
            }

            float ReadFloat(const wchar_t* File, const wchar_t* Key, float Default)
            {
                wchar_t Text[64];
                GetPrivateProfileStringW(L"Client", Key, L"", Text, 64, File);
                return Text[0] ? (float)_wtof(Text) : Default;
            }

            void WriteFloat(const wchar_t* File, const wchar_t* Key, float Value)
            {
                wchar_t Text[64];
                swprintf_s(Text, L"%g", Value);
                WritePrivateProfileStringW(L"Client", Key, Text, File);
            }

            float Clamp(float Value, float Min, float Max) { return Value < Min ? Min : Value > Max ? Max : Value; }
        }

        void Load()
        {
            wchar_t File[MAX_PATH];
            if (!SettingsPath(File))
                return;
            auto& S = Settings;
            S.bCustomFOV = ReadFloat(File, L"CustomFOV", 0) != 0;
            S.FOV = Clamp(ReadFloat(File, L"FOV", S.FOV), 60.f, 120.f);
            S.BuildSensitivity = Clamp(ReadFloat(File, L"BuildSensitivity", S.BuildSensitivity), 10.f, 500.f);
            S.EditSensitivity = Clamp(ReadFloat(File, L"EditSensitivity", S.EditSensitivity), 10.f, 500.f);
            S.bSimpleEdit = ReadFloat(File, L"SimpleEdit", 0) != 0;
            S.bDisablePreEdits = ReadFloat(File, L"DisablePreEdits", 0) != 0;
            S.bResetOnRelease = ReadFloat(File, L"ResetOnRelease", 0) != 0;
            S.bUseCustomDiagonals = ReadFloat(File, L"CustomDiagonals", 1) != 0;
            S.ForwardDiagonalAngle = (int)Clamp(ReadFloat(File, L"ForwardDiagonalAngle", (float)S.ForwardDiagonalAngle), 0.f, 90.f);
            S.StrafeAngle = (int)Clamp(ReadFloat(File, L"StrafeAngle", (float)S.StrafeAngle), 0.f, 180.f);
            S.BackwardDiagonalAngle = (int)Clamp(ReadFloat(File, L"BackwardDiagonalAngle", (float)S.BackwardDiagonalAngle), 90.f, 180.f);
            S.bCustomResolution = ReadFloat(File, L"CustomResolution", 0) != 0;
            S.bPerformanceMode = ReadFloat(File, L"PerformanceMode", 0) != 0;
            S.ResolutionWidth = (int)Clamp(ReadFloat(File, L"ResolutionWidth", (float)S.ResolutionWidth), 640.f, 3840.f);
            S.ResolutionHeight = (int)Clamp(ReadFloat(File, L"ResolutionHeight", (float)S.ResolutionHeight), 600.f, 2160.f);
            S.bCrosshair = ReadFloat(File, L"Crosshair", 0) != 0;
            S.CrosshairStyle = (int)Clamp(ReadFloat(File, L"CrosshairStyle", 0), 0, 3);
            S.CrosshairSize = Clamp(ReadFloat(File, L"CrosshairSize", S.CrosshairSize), 2.f, 30.f);
            S.CrosshairThickness = Clamp(ReadFloat(File, L"CrosshairThickness", S.CrosshairThickness), 1.f, 6.f);
            S.CrosshairGap = Clamp(ReadFloat(File, L"CrosshairGap", S.CrosshairGap), 0.f, 20.f);
            S.bCrosshairOutline = ReadFloat(File, L"CrosshairOutline", 1) != 0;
            const wchar_t* ColorKeys[] = { L"CrosshairR", L"CrosshairG", L"CrosshairB", L"CrosshairA" };
            for (int i = 0; i < 4; i++)
                S.CrosshairColor[i] = Clamp(ReadFloat(File, ColorKeys[i], S.CrosshairColor[i]), 0.f, 1.f);
            S.RenderDistance = (int)Clamp(ReadFloat(File, L"RenderDistance", (float)S.RenderDistance), 10.f, 200.f);
            S.TextureBlur = (int)Clamp(ReadFloat(File, L"TextureBlur", (float)S.TextureBlur), 0.f, 15.f);
            S.MeshDetail = (int)Clamp(ReadFloat(File, L"MeshDetail", (float)S.MeshDetail), 10.f, 1000.f);
            S.CharacterDetail = (int)Clamp(ReadFloat(File, L"CharacterDetail", (float)S.CharacterDetail), 0.f, 4.f);
            S.ShadowQuality = (int)Clamp(ReadFloat(File, L"ShadowQuality", (float)S.ShadowQuality), 0.f, 6.f);
            S.EffectsQuality = (int)Clamp(ReadFloat(File, L"EffectsQuality", (float)S.EffectsQuality), 0.f, 4.f);
            S.FoliageDensity = (int)Clamp(ReadFloat(File, L"FoliageDensity", (float)S.FoliageDensity), 0.f, 100.f);
            S.ParticleRate = (int)Clamp(ReadFloat(File, L"ParticleRate", (float)S.ParticleRate), 0.f, 100.f);
            S.bPreferredSlots = ReadFloat(File, L"PreferredSlots", 0) != 0;
            {
                static const wchar_t* Keys[5] = { L"LoadoutSlot1", L"LoadoutSlot2", L"LoadoutSlot3", L"LoadoutSlot4", L"LoadoutSlot5" };
                for (int i = 0; i < 5; i++)
                    S.LoadoutSlot[i] = (int)Clamp(ReadFloat(File, Keys[i], (float)S.LoadoutSlot[i]), 0.f, 8.f);
            }
            S.bFog = ReadFloat(File, L"Fog", 1) != 0;
            S.bVolumetricFog = ReadFloat(File, L"VolumetricFog", 1) != 0;
            S.bAmbientOcclusion = ReadFloat(File, L"AmbientOcclusion", 1) != 0;
            S.bBloom = ReadFloat(File, L"Bloom", 1) != 0;
            S.bMotionBlur = ReadFloat(File, L"MotionBlur", 1) != 0;
            S.bDepthOfField = ReadFloat(File, L"DepthOfField", 1) != 0;
            S.bLensFlares = ReadFloat(File, L"LensFlares", 1) != 0;
            S.bReflections = ReadFloat(File, L"Reflections", 1) != 0;
            InterlockedIncrement(&SettingsVersion);
        }

        void Save()
        {
            wchar_t File[MAX_PATH];
            if (!SettingsPath(File))
                return;
            auto& S = Settings;
            WriteFloat(File, L"CustomFOV", S.bCustomFOV);
            WriteFloat(File, L"FOV", S.FOV);
            WriteFloat(File, L"BuildSensitivity", S.BuildSensitivity);
            WriteFloat(File, L"EditSensitivity", S.EditSensitivity);
            WriteFloat(File, L"SimpleEdit", S.bSimpleEdit);
            WriteFloat(File, L"DisablePreEdits", S.bDisablePreEdits);
            WriteFloat(File, L"ResetOnRelease", S.bResetOnRelease);
            WriteFloat(File, L"CustomDiagonals", S.bUseCustomDiagonals);
            WriteFloat(File, L"ForwardDiagonalAngle", (float)S.ForwardDiagonalAngle);
            WriteFloat(File, L"StrafeAngle", (float)S.StrafeAngle);
            WriteFloat(File, L"BackwardDiagonalAngle", (float)S.BackwardDiagonalAngle);
            WriteFloat(File, L"CustomResolution", S.bCustomResolution);
            WriteFloat(File, L"PerformanceMode", S.bPerformanceMode);
            WriteFloat(File, L"ResolutionWidth", (float)S.ResolutionWidth);
            WriteFloat(File, L"ResolutionHeight", (float)S.ResolutionHeight);
            WriteFloat(File, L"Crosshair", S.bCrosshair);
            WriteFloat(File, L"CrosshairStyle", (float)S.CrosshairStyle);
            WriteFloat(File, L"CrosshairSize", S.CrosshairSize);
            WriteFloat(File, L"CrosshairThickness", S.CrosshairThickness);
            WriteFloat(File, L"CrosshairGap", S.CrosshairGap);
            WriteFloat(File, L"CrosshairOutline", S.bCrosshairOutline);
            const wchar_t* ColorKeys[] = { L"CrosshairR", L"CrosshairG", L"CrosshairB", L"CrosshairA" };
            for (int i = 0; i < 4; i++)
                WriteFloat(File, ColorKeys[i], S.CrosshairColor[i]);
            WriteFloat(File, L"RenderDistance", (float)S.RenderDistance);
            WriteFloat(File, L"TextureBlur", (float)S.TextureBlur);
            WriteFloat(File, L"MeshDetail", (float)S.MeshDetail);
            WriteFloat(File, L"CharacterDetail", (float)S.CharacterDetail);
            WriteFloat(File, L"ShadowQuality", (float)S.ShadowQuality);
            WriteFloat(File, L"EffectsQuality", (float)S.EffectsQuality);
            WriteFloat(File, L"FoliageDensity", (float)S.FoliageDensity);
            WriteFloat(File, L"ParticleRate", (float)S.ParticleRate);
            WriteFloat(File, L"PreferredSlots", S.bPreferredSlots);
            {
                static const wchar_t* Keys[5] = { L"LoadoutSlot1", L"LoadoutSlot2", L"LoadoutSlot3", L"LoadoutSlot4", L"LoadoutSlot5" };
                for (int i = 0; i < 5; i++)
                    WriteFloat(File, Keys[i], (float)S.LoadoutSlot[i]);
            }
            WriteFloat(File, L"Fog", S.bFog);
            WriteFloat(File, L"VolumetricFog", S.bVolumetricFog);
            WriteFloat(File, L"AmbientOcclusion", S.bAmbientOcclusion);
            WriteFloat(File, L"Bloom", S.bBloom);
            WriteFloat(File, L"MotionBlur", S.bMotionBlur);
            WriteFloat(File, L"DepthOfField", S.bDepthOfField);
            WriteFloat(File, L"LensFlares", S.bLensFlares);
            WriteFloat(File, L"Reflections", S.bReflections);
        }
    }
}
