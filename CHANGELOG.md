# Changelog

Builds are identified by the git commit in the launcher title bar. "Untested" means not yet played by the owner.

## v1.0.3

Launcher only; the graphics are the same as in v1.0.1.
- **Full-screen launcher sat small in the top left** with black around it (Proton, game mode): it now grows to fill the screen and stays centred, so the close button is in its corner.
- "Start from Steam": the last line of step 3 was cut off.

## v1.0.2

Launcher only; the graphics are the same as in v1.0.1.
- **Close button in the launcher**: the top right corner of the window has its own, on every screen. A full-screen window (Proton, game mode) has no title bar to close it with. Mouse and controller both reach it.
- **Controller in the launcher**: Start now plays, any of the four controller slots works, LB/RB land on the page's first control, the header shows the buttons while a controller is in use, and pressing Play twice no longer starts a second game. Tried with a simulated controller, not a real one.
- "Start from Steam" now says how to get the launcher window from Steam (leave out `--play`), for changing settings in Big Picture.

## v1.0.1

From installing v1.0.0 on a clean copy of the game.
- **Launcher had no artwork on a normal install** (flat blue and brown, no Ty, no logo): it only looked for the pictures in `PC_External`, which is a texture pack and not part of the Steam game. It now reads them from the game's `Data_PC.rkv`, and still prefers a `PC_External` file where there is one. If neither has a picture, a drawn sunset takes the place of the flat colours.
- **Installing over an older version reset the F10 panel key**: any key given by name, such as `F9`, was taken for "off" and became F10. Your key is kept now.
- **Uninstalling left files behind**: shader copies, session reports and test pictures in the `tyrender` folder are now removed too. Your own files and the pictures in `Screenshots` stay.
- **Setup asked for administrator rights** although it seldom needs them. It now asks only when the game folder, or files an older setup left there, are write-protected. Settings and logs then stay open to the player.
- The renderer no longer saves a copy of every game shader (`[debug] DumpShaders`, now 0 by default), and the log starts with the version and build.

## v1.0.0

Checked in the game on the owner's PC (level 1: start, portal, lilies, grass) and passed by the owner. Items marked otherwise were only seen in a small stand-in program that runs the real renderer. Other levels were not checked.

From the owner's playtest of 2026-12-23
- **Glow that switched on and off with the view**: the brightest 16 draws were picked by their place in the draw order, which changes with the view. Glowing things are now grouped into lamps with a place in the world, which stay when they leave the picture and change smoothly.
- **Portal light barely reached the ground**: it was only a blur around the bright shape. Lamps now light the surfaces around them, by distance and direction. `[emit] Radius` has no use any more.
- **Portal and other glowing things cast shadows**: the four strongest lamps (`[emit] Shadows=4`, 0 = off, also in F10) within `ShadowRange=2000` of the camera. Shadows fade in with distance, and when another lamp takes over. Only things in the picture can block the light. About 0.9 ms at the portal.
- **Grass looked lit up in the shade**: grass blades get a tenth of the bounce light (`[gi] GrassLight=0.1`) and give none. Grass shadows now follow the shadow darkness; they stayed light when the ground got darker. Very dark surfaces also reflect less.
- **Lily flowers almost black in the shade** with dark shadows: petals and leaves are now never darker than the original game's shadow (`[light] PlantShade=1`).
- **Bump per surface**: stronger on wood, gentler and coarser on ground, chosen by texture name; names that say nothing are sorted by hand so far for the start area (the log lists the rest) (`[pbr] SurfaceBump=1`, `WoodBump=1.25`, `GroundBump=0.4`). No extra texture reads.
- **F10**: "All effects" compares with the original game at one key press (not saved), fog strength goes to 12, the comparison pictures say on the screen which effect is being photographed (not in the files), and the panel comes back when they are done.
- **Possible crash in the bounce light** when the game had not yet used a certain driver function (seen in the stand-in only).
- **Text in the world stays readable** ("PRESS R TO ENTER", "TWO UP"): it is kept out of fog, shading, bounce light and portal light, casts no shadow from its flat cards, and is laid over the picture afterwards (`[text] Clear=1`).
- **Lily petals and leaves no longer turn black from contact shading**: they are thin and let light through, so at least 85 percent of the light stays (`[ao] PlantLight=0.85`).
- **Water, glow, characters and grass were not marked for the bounce light in the game**: the mark was kept in the window's alpha, which does not survive there. They now have a small depth buffer of their own.
- **"Original game" pictures** still had this mod's shine and fog settings. They are now off as well.

Launcher redesign
- Themed after the game's menus, with the art and menu font read from your installed game (nothing from the game is shipped): a home screen with graphics quality and a large Play button, and a Settings view with a side menu (Effects, Light & shadow, Fog & air, Picture, Tools). Every setting has its description and cost next to it. The window is sharp on scaled displays. Enter plays, Esc goes back; mouse, keyboard and gamepad work.
- The home screen shows the title screen's own 3D logo, drawn from your installed game. The chosen quality and Play are plain plates, so nothing is cut off at the bottom of the window.
- "Distance haze" goes up to 12, like "Fog strength" in the F10 panel. A value set in the game is shown and kept unless you move that slider, reset the sliders or pick a quality.

Fixed
- **Fire, water, glow and leaf cards ignore the fog** (#4, #115, #82): the game draws them after the fog pass. They now take the same fog as what is behind them (`[fog] LateVolume=1`). The older boost keys could not work, because the game's own fog is zero before its start distance; they are now neutral and only used with `LateVolume=0`.
- **Fog too heavy looking down**: density below the camera is capped (`[atmos] DownDensity=1.0`: no denser than at camera height; it could reach 20 times). In the game, sand seen from above went from 217/134/83 to 210/111/51 at 1.0 instead of 3.0; without the mod it is 207/89/17.
- **Shaded water turned blue** (#82): the cool shadow tint also acted on water, so it no longer fitted the lilies next to it. Water now keeps the game's own shadow colour (`[light] WaterShade=0`), and the ground seen through it loses the tint too.
- **Hard water edge from above** (#104, part of #5): `[atmos] WaterFog` thickened the fog a second time over water and over characters, with a hard edge. Default is now 0.
- **Crash in the main menu, missing grass, very likely Ty drawn as shards**: the game listed the variables this mod adds to its shaders, did not know them and used them anyway, reading and writing outside its own data. They are now hidden from the game. On the PC: 4 crashes in 78 starts without the fix, none in 43 with it.
- **Exploded characters, second cause**: when the game deletes a shader and the driver hands out its number again, the renderer applied the old shader's state to the new one, so a character could be drawn with a world shader. Reproduced and fixed in the stand-in. Logged as `[ids]`.
- **Portal and fire light** (#9, #84, #100): light from things drawn late was thrown away, glowed white instead of in its own colour, and included the invisible border of glow textures. Now in the right colour and tinted by the surface it falls on. `[emit] Enable` is still 0 by default; switch it on in F10 or the launcher.
- **F10 froze the game**: Windows took F10 as its window-menu key and the game drew nothing until the next key press. The key no longer reaches Windows. Seen on the PC, reproduced and fixed in the stand-in.
- **Dark line on cliff corners** (#103): it came from the contact shadows, which shaded surfaces turned away from the sun. They now only act on sun-facing surfaces inside the shadow maps (outside them every surface counted as sunlit, which darkened whole rock faces), skip everything beyond their range, and do less work per pixel.
- **Esc in the F10 panel opened the pause menu**, and the arrows moved Ty: the game no longer sees the panel's keys while it is open.
- **Portal and fire light work in the game**, still off by default: textures of large levels no longer lose their names (the portal had), the 16 light slots go to lights that are visible, and the glow no longer piles up from frame to frame. Cost 0.1 to 0.35 ms, was 4 to 5. Strength 2.5 and Spread 3 so the ground is visibly lit.
- Portal light can no longer burn out to white, and one bad pixel can no longer spread into a block.
- Nine shadow-only shaders logged a failed fog rewrite (AMD: `finalColor` undeclared). They have no colour to fog and are now left alone; nothing was visibly wrong.
- **Portal light flooded the sky**: the sky and the levels' reflection maps are tagged emissive, so with portal light on they acted as lamps and, being the largest, pushed the real ones out. They no longer light anything (`[emit] SkipNames`). Suspected cause of the coloured glow seen on the PC; not yet re-checked there.
- **#134 did not compile** (missing forward declarations). Its changes are included here.
- Changing settings in a running game now reaches every shader (shadow strength and light did not); `[shadows] MapScale` is only read at start; `snap.req` names are cleaned, and it includes the F10 panel when that is open. With portal light on, the log names every texture that throws light.

Added
- **Launcher: "Turn them off"** next to the warning about the game's own MSAA and SSAO. Measured on the owner's PC (2560x1440, RX 7600 XT): 31.3 ms per frame with both on, 16.7 ms with both off, all mod effects on. Only pressed by the player; the first original settings.ini is kept.
- **Textures sorted by the game's own drawing**: textures missing from the list light their surroundings when the game draws them additively (`[emit] AutoUntagged=1`, off by default because water splashes flooded the picture). `[tex] UseLog=1` writes `tyrender\texture_use.csv`: how the game draws every texture next to its tags. Off by default.

Changed
- **F10 panel** (#12, #79): 34 settings in seven groups, scrolls, larger text, On/Off switches, hold to repeat. Missing keys show the real default instead of the lowest value. Enter or F10 keeps the changes, Esc undoes them.
- **Test tools in F10**: "Take comparison pictures" saves 12 pictures with one effect changed in each; "Record light changes" logs 15 seconds of picture colour next to the light values. Both go to `Screenshots\test_<time>\`. Meant for the cliff line (#103) and the slow brightness ramp (#5).
- **Launcher**: short texts, one line of help, plain names, a smaller window, and a switch for portal and fire light. It re-reads the settings when it comes to the front, so it no longer overwrites changes made in F10.

## Unreleased (main after v0.3.5, up to 4a2ef95)

- Launcher: simpler default window (quality presets, one performance readout, Play, and a Customise button). The controls moved into tabs (Effects, Light & shadow, Air & fog, Picture, Advanced); every setting is still there.

Added
- **Defaults agree**: the AO crevice strength (0.60) and sharpening (0.35) defaults in the renderer now match the launcher's sliders. Players who use the launcher already had these values written on Play.
- **Reference docs**: the reference pages are in `docs/reference/` (start at its README). README defaults now match the code.
- **tyrender.log paths**: paths are relative to the game folder and the Windows user name is replaced by `<user>`.
- **Session report for bug reports**: each start writes `tyrender\logs\TYHD_report_<time>_<build>.txt` (hardware and OS basics, settings, frame times for the first 5 minutes, events). Local only, nothing is sent. Launcher Advanced tab has a Report a problem / open logs folder button. `[report]` in tyrender.ini.
- **F10 settings overlay** (#12): in game, F10 opens a small panel with live brightness, saturation, sharpen, vignette, fog intensity, AO on/off, tess level and shadow taps. `[overlay] Key=F10`, `0` = off. Untested.
- **F10 overlay default**: the code default for `[overlay] Key` is now F10, matching the shipped ini (it was `0`, so F10 did nothing in a fresh setup). Untested.
- **Water flicker fix** (#5): `[pbr] WaterStable=1` (default on) drops bump, relief, specular and sky Fresnel from water-tagged draws, aimed at the blue flicker on Ty. Untested.
- **Distance LOD** (#10): `[lod] Enable/GI/AO/Fog`, `Start=1500`, `End=6000`, `MinScale=0.35`. Off by default. Untested.
- **Tessellation distance LOD** (#10, #60): `[lod] TessEnable`, default off. Untested.
- **Shadow LOD** (#10, #78): `[lod] Enable=1` + `Shadow=1` drops the 3x3/4x4 filter grid on the far shadow cascades (2 and 3), 8 taps instead of 17. Off by default. Untested.
- **Fog consistency** (#4): `[fog] SeeThruDepth=0` and `LateEmitters=0` (both off by default). Untested.
- **Emitter light injection** (#9, phase 2): `[emit] Enable=0` (off by default); ranks emitter draws by screen area for the `MaxEmitters` cap. Untested.
- **GI checker** (#7, #75): `[gi] Checker` halves the GI trace per frame. Untested.
- **Material classes** (#44, #48): one class lookup replaces the separate texture-flag tests. No intended visual change. Untested.
- **Settings clash guard** (#13): warns in the log when the game's own SSAO/MSAA is on (`[clash] Check=1`).
- **Water debug** (#5): `[pbr] DebugWater` bitmask to bisect the blue flicker on Ty (#62). **Emitter blur** `[emit]` wider portal blur, default off (#61).
- **Overlay fixes** (#12): the overlay toggle is focus-free and uses explicit draw state; the key default changed to F10 in #102 (existing inis keep `Key=0` and need `Key=F10`); explicit draw state and focus-free toggle (#54, #59, #63). Untested in level.
- **Automated playtest** (`tools/playtest`, #64, #65): boots variants, takes screenshots, checks flicker and overlay. Runs only in phase TEST and takes `C:\CLAUDE\LOCK\game.lock` (#66).
- **Water fog mask** (#5, #92): `[fog] WaterMaskSoft` softens the water-fog mask edge. Off by default. Untested.
- **GI far ring** (#7, #93): `[gi] AtrousFar` uses a 3x3 ring beyond `[lod] Start`. Off by default. Untested.
- **Water names** (#4, #106): `[fog] WaterNames` lists extra texture names (lily pads) that WaterBoost also fogs. Default empty. Untested.
- **Launcher** (#111, #112): simpler default window (presets, one performance readout, Play, Customise), expanded view with tabs (Effects, Light & shadow, Air & fog, Picture, Advanced), gamepad (XInput) navigation for Big Picture and Steam Deck. Untested.
- **README** (#107, #108, #109): old A/B pairs removed, three build `4a2ef95` pairs with technical captions.
- **Playtest harness** (#91): progress log, status.json, plan files, request queue, focus fix, visual review step.

Fixed
- F11 A/B: the "off" frame skips AO, GI, atmosphere, FX, shadow strength, tess LOD, light amounts and emit, so it is closer to vanilla (#96). Untested.

Playtest of 4a2ef95 (owner, Ultra, 2026-10-18)
- Good: sky and red rock fade smoothly with no hard steps, fog looks good, trees look fine, no crashes, F11 screenshots work, tessellation floor lift is on.
- Open: F10 overlay does nothing; water brightness ramps slowly on the character (GI off the blue texture, not a frame flicker, #5); lilies and rocks look brighter than the water under them and the fog is heavier from the top down (#4); sharp shadow line on the bridge near the fire; fire is not fogged; tree frog still broken (not noticeable); water outline from above looks off; textures not emissive (known).

Known
- `[emit] Enable=1` renders a flat white upper band and stripes in the autoplaytest view (portal variants, 4a2ef95 era); keep it off.

Changed
- Fog hue stays fixed as the camera turns (#3). Untested after the latest change.
- Sky and painted rock are fogged by `[atmos] SkyFogDist` (#58). Untested.
- Water draws are fogged by WaterBoost (#4, #74). Untested.

## v0.3.5 (c255ae8)

Fixed
- Fog colour no longer changes with camera direction (#3); fog is 20% thinner by default and less tinted; new `[atmos] FogSaturation`, `HazeHue`, `FogAmount` defaults; the painted skybox is fogged.
- AO flicker and grain gone; AO fades out in thick fog (`[ao] FogFadePower`, default 2) (#1, #6).
- TAA ghosting reduced (#2).
- Half-res GI mask saves GPU time (#7).

Added
- Water fog option `[atmos] WaterFog` and `[pbr] SkyFresnelSkipWater` (#5).
- Surface relief slider now works; `[tess] ReliefDepth`, `ReliefCurve`, `ReliefKnee` (#41).
- Footprint glow clamp `[decal] Clamp` (off by default) (#8).
- F11 A/B screenshot hotkey `[shots] Key` (#14).
- Launcher embeds the DLL and default ini; title bar shows version and build id.
- Tessellation portability guards for older GPUs (#16); portal-light emitter logging `[spill] LogEmitters` (off).

Known
- Trees can look slightly dark in thick fog on the second level; character and grass shadows show a faint checkerboard pattern; Ultra costs a lot of GPU time.
- The title still says `v0.3.5-rc`.
