# ogfn-custom-settings (12.41)

Adds your own tab to the Fortnite settings menu, with real settings rows that look and work like the game's own (sliders, arrows, option bars, the description panel on the right). It also adds a few rows to the game's own tabs, in the places current Fortnite has them.

![preview](preview.png)

## The Shatter tab

- **Camera:** custom FOV, with a 60 to 120 slider
- **Resolution:** custom (stretched) resolution, for example 1440x1080 stretched. Your monitor's resolution is not changed
- **View Distance & Detail:** render distance, mesh simplify distance, character detail, texture blur, grass and foliage
- **Shadows & Lighting:** shadow resolution, ambient occlusion, volumetric fog, fog, reflections
- **Effects & Post Processing:** effects quality, particle amount, bloom, motion blur, depth of field, lens flares
- **Building:** Simple Edit, Disable Pre-Edits, Reset on Release
- **Crosshair:** style, size, thickness, gap, outline, color, drawn in the middle of the screen during matches

Every graphics row leaves the game's own value alone while it's at its default.

While the tab is open the menu background turns pink (`#fc43e3`), and it goes back when you switch tabs. Values save to `%LOCALAPPDATA%\Shatter\client.ini` and load again next launch.

## Rows added to the game's tabs

- **Mouse & Keyboard:** Building Sensitivity and Editing Sensitivity (10% to 500% of your look sensitivity, like current Fortnite's build and edit multipliers), and Custom Diagonals (forward diagonal, strafe and backward diagonal angles)
- **Video:** a Performance option on Graphics Quality, and 360 on the Frame Rate Limit list
- **Game:** Preferred Item Slots, with a Configure page that picks what goes in each of the 5 slots

## 12.41 only

This branch only works on 12.41 (`++Fortnite+Release-12.41-CL-12905909`). The 19.10 version is on the [`19.10`](../../tree/19.10) branch.

It calls engine functions directly by address and reads class fields by offset. Those values were pulled out of the 12.41 exe with IDA and an SDK dump, and every build moves them around, so on any other version they point at the wrong thing. The code checks the exe timestamp first and does nothing if it isn't 12.41.

## How it works

- Hooks the settings registry so a Shatter collection gets built and registered next to the game's own ones
- Each row gets a data source that reads and writes the values in `CustomSettings.h`. The sliders are the game's own slider rows (the ones mouse sensitivity uses)
- 12.41's options menu registers its tabs one by one and clears them every time it closes. So on every menu event the code checks the tab list and adds the Shatter tab again if it's missing, using one of the game's existing tab layouts
- The rows in the game's own tabs are found by their dev names (`MouseSensitivityCollection`, `GraphicsQuality`, `CombatCollection`...) and added next to them each time the menu builds a new registry
- The pink background swaps the brush on the page's `M_UI_SettingsPanelBG` border, and puts the original back when you leave the tab
- The tab icon is a PNG built into the DLL (`TabIcon.h`), loaded as a texture at runtime
- Custom FOV hooks `GetFOVAngle` on the local camera manager and scales the result, so ADS zoom still works
- Building and editing sensitivity scale the player controller's `InputYawScale` / `InputPitchScale` while you hold the building or editing tool, and put the game's values back when you switch to anything else
- Custom resolution hooks `GetProjectionData` on the local player and sets `r.ScreenPercentage`, so the 3D view renders smaller and gets stretched while the UI stays sharp
- The graphics rows and Performance send console variables (`r.ViewDistanceScale`, `r.MipMapLODBias`, `sg.*` groups and so on), and character detail forces a LOD on character meshes
- Custom diagonals hook the movement component's `ConsumeInputVector`, max speed and acceleration, and turn the input direction to the chosen angles. Stick angles in between are spread out, so analog movement still works
- Simple Edit, Disable Pre-Edits and Reset on Release hook the edit flow on the player controller (`BuildTweaks.cpp`, `SimpleEdit.cpp`)
- Preferred Item Slots moves picked-up items into the slot picked for their type and calls `ClientForceUpdateQuickbar`
- The crosshair draws with `K2_DrawLine` from the HUD's `ReceiveDrawHUD`
- The window's X button and Alt+F4 close the game again (settings get saved first)

It's written as a drop-in for Tellurium. See [GUIDE.md](GUIDE.md) for setup.

## Credits

Built on [Tellurium](https://github.com/plooshi/Tellurium) by Sarah (plooshware). Tellurium is the redirect / SSL bypass DLL this plugs into, all credit to her for it.
