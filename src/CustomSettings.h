#pragma once

namespace Tellurium
{
    namespace CustomSettings
    {
        enum class CrosshairStyle : int { Cross, Dot, Circle, CrossAndDot };

        struct FSettings
        {
            bool bCustomFOV = false;
            float FOV = 90.f;

            float BuildSensitivity = 100.f;
            float EditSensitivity = 100.f;
            bool bSimpleEdit = false;
            bool bDisablePreEdits = false;
            bool bResetOnRelease = false;

            bool bPreferredSlots = false;
            int LoadoutSlot[5] = { 1, 2, 3, 5, 8 };

            bool bUseCustomDiagonals = true;
            int ForwardDiagonalAngle = 45;
            int StrafeAngle = 90;
            int BackwardDiagonalAngle = 135;

            bool bCustomResolution = false;
            bool bPerformanceMode = false;
            int ResolutionWidth = 1440;
            int ResolutionHeight = 1080;

            bool bCrosshair = false;
            int CrosshairStyle = (int)CrosshairStyle::Cross;
            float CrosshairSize = 8.f;
            float CrosshairThickness = 2.f;
            float CrosshairGap = 3.f;
            bool bCrosshairOutline = true;
            float CrosshairColor[4] = { 0.f, 1.f, 0.9f, 1.f };

            int RenderDistance = 100;
            int TextureBlur = 0;
            int MeshDetail = 100;
            int CharacterDetail = 0;
            int ShadowQuality = 0;
            int EffectsQuality = 0;
            int FoliageDensity = 100;
            int ParticleRate = 100;
            bool bFog = true;
            bool bVolumetricFog = true;
            bool bAmbientOcclusion = true;
            bool bBloom = true;
            bool bMotionBlur = true;
            bool bDepthOfField = true;
            bool bLensFlares = true;
            bool bReflections = true;
        };

        extern FSettings Settings;
        extern volatile long SettingsVersion;

        void Load();
        void Save();
    }
}
