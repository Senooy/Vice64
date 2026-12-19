<div align="center">

# Vice64

**Play Super Mario 64 (`libsm64`) & Original 1996 N64 Princess Peach natively inside GTA VI on VODKA 0.7.7+**

![Version](https://img.shields.io/badge/version-0.9.0-red?style=for-the-badge)
![Platform](https://img.shields.io/badge/platform-Windows%20x64-0078D6?style=for-the-badge)
![Runner](https://img.shields.io/badge/VODKA-0.7.7%2B%20(stock)-success?style=for-the-badge)
![API](https://img.shields.io/badge/Direct3D%2012-Standalone%20Hook-8A2BE2?style=for-the-badge)
![Performance](https://img.shields.io/badge/Duo%20Frame%20Cost-~31%20%C2%B5s-brightgreen?style=for-the-badge)

*Full Story Mode playable from A to Z • Simultaneous Mario & Peach Duo • SM64 Bowser-Spin Throws • 100% unmodified `vodka.exe`*

</div>

---

## Table of Contents

- **Part 1 — Player Guide**
  - [What is Vice64?](#what-is-vice64)
  - [Simple 3-Step Installation (1-Click)](#simple-3-step-installation-1-click)
  - [Controls Guide](#controls-guide)
  - [Live Settings (`tune.cfg`)](#live-settings-tunecfg)
  - [Manual Installation & Clean Uninstall](#manual-installation--clean-uninstall)
  - [Troubleshooting](#troubleshooting)
- **Part 2 — Under the Hood & Contributing**
  - [Project Architecture](#project-architecture)
  - [How Vice64 Works Technically](#how-vice64-works-technically)
  - [Building from Source & Running Tests](#building-from-source--running-tests)
  - [How to Contribute & Open a Pull Request](#how-to-contribute--open-a-pull-request)
  - [GTA VI `1.0.2.1` Native ABI & RAGE9 Safety Rules](#gta-vi-1021-native-abi--rage9-safety-rules)
- [Legal Notice & Licenses](#legal-notice--licenses)

---

# Part 1 — Player Guide

## What is Vice64?

**Vice64** is a standalone C++20 mod (`.asi` plugin for **VISE**) that brings **real Super Mario 64 physics** (`libsm64`) and authentic 1996 N64 models directly into **GTA VI** on stock **VODKA 0.7.7+**, without ever modifying `vodka.exe` or your game archives.

- **Authentic Super Mario 64 movement & combat**: double/triple jump, long jump, backflip, dive, swimming, ground pound, Goomba stomp, BLJ turbo, vehicle surfing, and smooth door traversal / breaching.
- **SM64 Bowser-Spin Grab & Throw (`R2` / `RT`)**: grab nearby NPCs, vehicles, or dynamic props, spin them around Mario by rotating the Left Stick just like Bowser in SM64, and launch them across Vice City! NPCs transition straight into live **Euphoria ragdoll** so they bounce and splat naturally off walls and cars, and vehicles orbit around Mario with full physics.
- **Simultaneous Mario + Original 1996 N64 Princess Peach Duo (`duo=on`)**:
  - **Jason** becomes **Mario 64**; **Lucia** becomes the **original 1996 N64 Princess Peach** (776 triangles + 6 RGBA16 textures extracted at runtime from your own US SM64 ROM — zero copyrighted assets are distributed).
  - In free roam, missions, cars (driver + passenger), cutscenes, and Photo Mode, **both characters render simultaneously**.
- **Full Story Mode A-to-Z compatibility**:
  - 15-part procedural rig mapped onto the GTA VI skeleton for **3D N64-style weapons** (pistol, SMG, shotgun, rifle, sniper, RPG, Molotov, grenade, sticky bomb, knife, bat), holstered back weapons, and up to **2 N64 heist duffel bags**.
  - Driving with **2-bone steering wheel IK**, **L2** social interactions (Greet/Antagonize), minigames (safes, key cloners), wall cover, ladders, cutscenes, and New Game intro.
- **Authentic SM64 Audio with GTA VI Subtitles Preserved**:
  - Real-time 32 kHz stereo N64 synthesizer driven from your ROM, with anti-repetition shuffle-bag Mario voicelines and **100% of GTA VI subtitles preserved** (`voice_cut=off`).
  - Playing as **Princess Peach (Lucia)** automatically mutes Mario's voicelines so she keeps her native voice.
- **Native Direct3D 12 G-Buffer Rendering (DLSS / Frame Generation / Reflex 2 Ready)**:
  - Renders directly into GTA VI's deferred G-buffer with proper lighting, dynamic soft shadows, and independent per-character motion vectors (`RT4`).
  - Ultra-lightweight: **~31 µs/frame** for a full Mario + Peach Duo scene (< 0.2% of a 60 FPS frame budget).

---

## Simple 3-Step Installation (1-Click)

### What You Need
1. **GTA VI (`1.0.2.1`)** running on **VODKA `0.7.7+`** (unmodified `vodka.exe`).
2. Your own **legally obtained Super Mario 64 (USA) ROM** (`8,388,608` bytes).
   - `.z64`, `.v64`, and `.n64` are all accepted — the installer automatically byteswaps `.v64`/`.n64` to `.z64` and verifies the SHA-256 checksum (`17ce077343c6133f8c9f2d6d6d9a4ab62c8cd2aa57c40aea1f490b4c8bb21d91`).

### Install in 3 Easy Steps
1. **Download & Extract**
   Download **`Vice64-0.9.0-VODKA.zip`** from the [Latest GitHub Release](https://github.com/Senooy/Vice64/releases/latest), right-click it, and click **Extract All…**
   *(Do not run the installer directly from inside the ZIP preview.)*
2. **Run `Install-Vice64.cmd`**
   Double-click **`Install-Vice64.cmd`** in the extracted folder:
   - Automatically locates your **VODKA** folder (`%APPDATA%\app.skuza.vodka\launcher-config.json` or `%LOCALAPPDATA%\VODKA`).
   - Safely coexists with an existing **VISE** install (or installs the minimal VISE 0.4.0 core if you don't have it yet, without overwriting other plugins or your `vise.ini`).
   - Installs **`mods\vise_bootstrap.dll`** and **`plugins\Vice64.asi`**.
   - Opens a file picker so you can select your **Super Mario 64 (USA) ROM** *(tip: dropping your ROM next to `Install-Vice64.cmd` before launching it lets the installer auto-detect it!)*.
3. **Launch & Play**
   Start **GTA VI** normally from the **VODKA Launcher**. Once in-game, press **`F3`** (keyboard) or hold **`R3 + D-Pad Left`** (controller) to switch into Vice64 — and press **`F4`** anytime to show/hide the live in-game controls overlay!

> [!TIP]
> **Automatic Updates Built-In**: Vice64 checks GitHub Releases silently in the background (`auto_update=on`), verifies new builds with **SHA-256**, and `mods\vise_bootstrap.dll` automatically applies them on your next launch before GTA VI loads the plugin (preserving your personal `tune.cfg` and `baserom.us.z64`). Set `auto_update=off` in `tune.cfg` to disable.

> [!TIP]
> In **VODKA Launcher → Mods**, both **VISE** and **`Vice64.asi`** appear with a 1-click toggle. Turning VISE off in the launcher cleanly disables Vice64 too (`mods\vise_bootstrap.dll` automatically stays dormant when VISE is toggled off).

---

## Controls Guide

DualSense (USB & Bluetooth), Xbox/XInput controllers, and **PC Keyboard & Mouse** (auto-adapting to **QWERTY**, **AZERTY**, and **QWERTZ** via Windows physical scan codes — every key is also live-rebindable in `tune.cfg`) work out of the box with zero setup.

| Action | DualSense (PS5) | Xbox / XInput | Keyboard & Mouse *(Auto QWERTY / AZERTY)* |
| :--- | :--- | :--- | :--- |
| **Toggle Vice64 On / Off** | Hold **R3** + **D-Pad Left** | Hold **RS** + **D-Pad Left** | **`F3`** |
| **Show / Hide In-Game Controls Overlay** | — | — | **`F4`** *(works anytime!)* |
| **Move** | Left Stick | Left Stick | **`W A S D`** *(QWERTY)* / **`Z Q S D`** *(AZERTY)* |
| **Slow Walk / Tiptoe (SM64)** | Tilt Left Stick gently | Tilt Left Stick gently | Hold **`Left Alt`** + Move |
| **Camera** | Right Stick | Right Stick | **Mouse** |
| **Jump (Double / Triple) & Swim** | **Cross (✕)** | **A** | **`Space`** |
| **Punch / Kick / Dive (SM64)** | **Square (□)** | **X** | **`Left Click`** *(or **`J`**)* |
| **SM64 Crouch / Long Jump / Ground Pound / BLJ** | **R1** | **RB** | **`Left Ctrl`** |
| **Bowser-Spin Grab & Throw** *(unarmed)* | **R2** + spin **Left Stick** | **RT** + spin **Left Stick** | **`G`** *(or **`Middle Click`**)* + swipe **Mouse** / spin **`WASD`** |
| **Instant BLJ Turbo** *(speedrun test)* | **L3** | **LS** | **`B`** |
| **Draw / Holster Weapon (Instant)** | Tap **L1** *(hold for wheel)* | Tap **LB** *(hold for wheel)* | **`Tab`** |
| **Aim / NPC Social Lock-On (Greet, Antagonize)** | **L2** | **LT** | **`Right Click`** |
| **Enter Vehicle / Loot / Interact / Safes** | **Triangle (△)** | **Y** | **`F`** *(+ **`E`** context interact)* |
| **Take Wall Cover** | **Circle (○)** | **B** | **`Q`** *(QWERTY)* / **`A`** *(AZERTY)* |
| **Native GTA VI Crouch** *(armed only)* | **Circle (○)** | **B** | **`C`** |
| **Recenter Camera Behind Mario** | **R3** *(short tap)* | **RS** *(short tap)* | **`R`** |

### How Bowser-Spin Grab & Throw Works (`R2` / `RT` / `G`)
1. Walk up to any **NPC**, **vehicle**, or movable prop while unarmed in Mario mode.
2. **Hold `R2`/`RT`/`G`** *(or quick-tap **`G`** / **`Middle Click`**)* to grab them.
3. **Spin the Left Stick in circles** *(controller)* — or **whip your Mouse left/right**, hold **`A`/`D`**, or circle **`WASD`/`ZQSD`** *(PC)* — to build angular momentum!
4. **Release `R2`/`RT`/`G`** *(or press **`Left Click`** / **`Square`** in tap mode)* to launch them at full speed based on your spin rate. Press **`Cross`/`A`/`Space`** to gently drop them instead.

---

## Live Settings (`tune.cfg`)

Edit `<VODKA>\plugins\Vice64\tune.cfg` **while the game is running** — Vice64 watches the file timestamp and reloads changes automatically every `0.5s` with no restart needed. Upgrading Vice64 never overwrites your personal `tune.cfg` (defaults are stored in `tune.cfg.default`).

| Key | Values | Default | Description |
| :--- | :--- | :---: | :--- |
| `char` | `auto` \| `mario` \| `peach` | `auto` | `auto`: Jason = Mario 64, Lucia = N64 Princess Peach |
| `duo` | `on` \| `off` | `on` | Render Mario **and** Princess Peach simultaneously when together |
| `auto_start` | `off` \| `on` | `off` | Enable Vice64 on frame 1 (ideal for New Game / Intro / trailers) |
| `auto_update` | `on` \| `off` | `on` | Background SHA-256-verified auto-updates from GitHub Releases (applied on next launch) |
| `voice_cut` | `off` \| `ambient` \| `all` | `off` | `off` preserves 100% of GTA VI subtitles alongside Mario voicelines |
| `vol` | `0.0` .. `1.0` | `0.75` | SM64 audio volume (auto-muted when playing as Princess Peach) |
| `cam` | `centered` \| `gta` | `centered` | Pulled-back centered camera or native GTA VI camera |
| `cam_dist` / `cam_h` | meters | `5.60` / `1.15` | On-foot camera distance and height |
| `cam_aim_dist` / `cam_aim_h` / `cam_aim_right` | meters | `4.15` / `1.36` / `0.68` | Over-the-shoulder aiming camera framing |
| `hide_mode` | `smart` \| `alpha` \| `hidden` | `smart` | `smart` keeps the ped out of DXR BVH (zero indoor flicker) + `alpha=0` on L2 |
| `multipass` | `off` \| `on` | `off` | `off` = single G-buffer draw/frame (recommended; zero duplication) |
| `rig` | `auto` \| `always` \| `off` | `auto` | `auto`: SM64 on foot/water, 15-part rig for weapons, cars & cutscenes |
| `veh_ik` / `veh_lag` / `veh_scale` | `on`/`off`, float | `on` / `1.00` / `0.86` | Steering-wheel IK, speed camera compensation, vehicle model scale |
| `kb_layout` | `auto` \| `qwerty` \| `azerty` | `auto` | Physical scan-code layout (`auto` = `WASD` on QWERTY, `ZQSD` on AZERTY) |
| `key_*` | Key/Mouse names | See `tune.cfg` | Rebind any key live (`key_toggle`, `key_help`, `key_jump`, `key_punch`, `key_bowser`, `key_crouch_sm64`, `key_walk`, `key_cover`, `LMB`, `RMB`, `MMB`, `NONE`, …) |

---

## Manual Installation & Clean Uninstall

### Manual Folder Layout
If you prefer installing manually into your VODKA directory (usually `%LOCALAPPDATA%\VODKA\`):

```text
<VODKA>/
├── vodka.exe                          # Stock, unmodified
├── vise_core.dll                      # VISE 0.4.0 core
├── xinput1_4.dll                      # VISE proxy (CLI launch + launcher detection)
├── vise.ini                           # VISE config
├── profiles/
│   ├── 1.0.2.1.json                   # GTA VI 1.0.2.1 PE profile
│   └── natives.1.0.2.1.json           # GTA VI 1.0.2.1 native hash table
├── mods/
│   └── vise_bootstrap.dll             # Absolute-path VISE loader (bypasses PreferSystem32)
└── plugins/
    ├── Vice64.asi                     # Vice64 plugin
    └── Vice64/
        ├── sm64.dll                   # libsm64 runtime library
        ├── tune.cfg                   # Live configuration
        └── baserom.us.z64             # Your own legal SM64 (US) ROM
```

### Clean 1-Click Uninstall
Close `vodka.exe` and double-click **`Uninstall-Vice64.cmd`** (or run `Install-Vice64.cmd /uninstall`):
- Removes only the files tracked in `.vice64-install-manifest.json`.
- Prompts whether to **keep or delete** your `baserom.us.z64` ROM.
- Keeps VISE intact if you already had it installed or use other `.asi` plugins.
- Never touches `vodka.exe` or your GTA VI saves.

---

## Troubleshooting

- **Nothing happens when I press `F3` in-game**
  1. Check `<VODKA>\vise.log` (confirms VISE loaded `Vice64.asi`) and `<VODKA>\plugins\Vice64\native.log` (shows exact error if `baserom.us.z64` is missing or has an invalid SHA-256).
  2. Open **VODKA Launcher → Mods** and confirm **Native mods** (`vise_bootstrap.dll`) and **VISE** (`Vice64.asi`) are enabled.
- **"Invalid ROM / SHA-256 mismatch" in the installer**
  - Only the **Super Mario 64 (USA)** ROM (`8,388,608` bytes, `.z64` / `.v64` / `.n64`) is supported. EUR/PAL, JP, Shindou, and ROM hacks have different memory layouts and will not work.
- **Why is `mods\vise_bootstrap.dll` required on VODKA 0.7.7+?**
  - The VODKA 0.7.7 Tauri/WebView2 launcher inherits Windows `ProcessImageLoadPolicy: PreferSystem32=True`, causing Windows to load `System32\xinput1_4.dll` instead of the local VISE proxy. VODKA's `mods\` loader loads DLLs by absolute path (bypassing `PreferSystem32` cleanly) while `vise_bootstrap.dll` still honors the launcher's VISE On/Off toggle.
- **Command-line (CLI) automation**
  ```cmd
  Install-Vice64.cmd /install -VodkaDir "C:\Path\To\VODKA" -RomPath "C:\Path\To\sm64.z64" -Yes
  Install-Vice64.cmd /uninstall -VodkaDir "C:\Path\To\VODKA" -Yes
  ```

---

# Part 2 — Under the Hood & Contributing

Want to understand how Vice64 works, tweak a mechanic, add a new N64 character, or open a Pull Request? Here is everything you need to get started.

## Project Architecture

Vice64 is organized as a **strictly acyclic 26-translation-unit C++20 DAG** (`core` → `audio` / `rig` / `sim` → `render` → `game`) with zero loose global state (all runtime state is owned by `Vice64Runtime`):

```text
├── src/
│   ├── core/                    # Zero D3D12 or VISE dependencies
│   │   ├── math.h               # V, Basis, makeBasis, wrapPi, lerpAngle, SM64<->World transforms, constexpr joaat32
│   │   ├── log.h / .cpp         # Thread-safe timestamped logger + dynamic dataDir via GetModuleHandleExW
│   │   ├── config.h / .cpp      # Atomic TuneConfig + mtime-based reloadIfChanged() + live keybinding parser
│   │   ├── input.h / .cpp       # DualSense (winmm) + XInput (active-slot mask) + physical scan-code keyboard/mouse
│   │   ├── overlay.h / .cpp     # F4 layered per-pixel-alpha in-game controls HUD (zero D3D12/DLSS interference)
│   │   └── updater.h / .cpp     # Background WinHTTP HTTPS + BCrypt SHA-256 GitHub Releases auto-updater
│   ├── audio/
│   │   ├── shuffle_bag.h        # Generic Fisher-Yates anti-repeat ShuffleBag<N>
│   │   └── audio_engine.h/.cpp  # 32 kHz stereo waveOut SM64 synthesizer + instant mute for Peach
│   ├── rig/
│   │   ├── peach_rom.h / .cpp   # Nintendo MIO0 decompressor (group10 @ 0x16D870) + Fast3D parser + 6 RGBA16 textures
│   │   ├── rig_types.h          # 15 Mario slices, 16 RAGE9 SKEL_* bones, GtaPose, WepKind, CarriedWeapons
│   │   ├── skeleton_rig.h/.cpp  # A-pose capture, 2-bone arm/leg IK, pre-indexed Mario/Peach part emitters
│   │   └── weapon_meshes.h/.cpp # Procedural armed animator + 11 3D N64 weapons + 2 heist duffel bags
│   ├── sim/
│   │   ├── sim_types.h          # SimFrame + SM64 action/animation IDs (including Bowser-Spin 0xB5..0xB8)
│   │   └── sm64_sim.h / .cpp    # libsm64 bridge, BCrypt SHA-256 ROM verifier, zero-copy pointer-swap savePrevPose()
│   ├── render/                  # Zero VISE dependencies (100% testable offline via test-native.exe!)
│   │   ├── scene_types.h        # Vertex64 (52 B), ShadowVert64 (24 B), Scene64, History64 (8 B/projection)
│   │   ├── depth_probe.h / .cpp # D3D12 occlusion query + COM marker for visibility testing
│   │   ├── gpu_pipeline.h/.cpp  # G-buffer (6 RTs) & shadow HLSL shaders, 10 PSOs, UploadRing64 (32 slots), threadpool prewarm
│   │   ├── scene_renderer.h/.cpp# Lock-free double-buffered Scene64, 7x7 terrain shadow grid, 1-div/vertex History64
│   │   ├── d3d12_hook.h / .cpp  # COM vtable + IAT D3D12CreateDevice hook (lock-free 16k RTV/DSV cache, 1-branch bailout)
│   │   └── exports.cpp          # C exports (Vice64SceneV2, Vice64DepthV1) for offline test harness
│   └── game/                    # GTA VI 1.0.2.1 integration layer (VISE SDK)
│       ├── game_types.h         # VISE aliases, constexpr INPUT_* hashes, PedPoseCache
│       ├── world_probe.h / .cpp # Ground/water/sun raycasts, DoorTracker (null-safe _IS_PROP_A_DOOR), pose & crouch queries
│       ├── ped_visual.h / .cpp  # Dirty-tracked ped hiding + unified player/partner PedWeaponTracker
│       ├── camera.h / .cpp      # Pulled-back centered camera (G::Freecam + wall collision + idle-cam dismissal)
│       ├── combat.h / .cpp      # HitCooldown + SM64 melee/ground-pound/stomp hit resolution
│       ├── voice_swap.h / .cpp  # Throttled GTA VI dialogue watcher + subtitle preservation
│       ├── partner_duo.h / .cpp # Partner discovery (PLAYER::_GET_PARTNER_PED / CPedGroup / vehicle) + 60 FPS Duo append
│       ├── vehicle_mode.h/.cpp  # Driving, steering wheel IK, 1-frame velocity lag compensation, clean exit
│       ├── rig_mode.h / .cpp    # Instant L1 draw/holster, rig/interaction/ladder/door-breach triggers, armed rendering
│       ├── sm64_mode.h / .cpp   # 30 Hz SM64 physics, reduced raycasts, BLJ, vehicle surfing, R2 Bowser-Spin grab & throw
│       └── plugin.h / .cpp      # Vice64Runtime, onTick() orchestrator, VISE_PLUGIN_ENTRY / SHUTDOWN
├── installer/
│   ├── Install-Vice64.cmd       # 1-Click hybrid batch + PowerShell 5.1 installer (auto-detect + ROM byteswap)
│   ├── Uninstall-Vice64.cmd     # Manifest-based clean uninstaller
│   ├── build-release.ps1        # Builds vise_bootstrap.dll + stages ROM-free ZIP + SHA256SUMS.txt
│   └── README.txt               # End-user quick-start bundled inside the release ZIP
├── licenses/                    # Third-party licenses (libsm64 CC0, VISE MIT)
├── vise_bootstrap.cpp           # VODKA 0.7.7+ mods\vise_bootstrap.dll VISE loader
├── test-native.cpp              # Offline D3D12 + physics + rig test suite (80+ assertions) & Duo microbenchmark
├── native-build.cmd             # Parallel MSVC C++20 build (/MP /arch:AVX2 /GL /LTCG)
├── sm64.def                     # Delay-load export definitions for sm64.lib
└── tune.cfg                     # Default live configuration
```

---

## How Vice64 Works Technically

1. **Standalone Direct3D 12 G-Buffer Injection** (`src/render/d3d12_hook.cpp`, `gpu_pipeline.cpp`, `scene_renderer.cpp`)
   - Hooks `ID3D12Device` / `ID3D12GraphicsCommandList` via COM vtable patching + `D3D12CreateDevice` IAT hook (with late-load `D3D12Core.dll` fallback) on unmodified `vodka.exe`.
   - Identifies GTA VI's deferred G-buffer pass (`6 RTs: 29/28/28/28/34/28`, Reversed-Z `GREATER_EQUAL`) and writes directly:
     - `RT0` (`R8G8B8A8_UNORM_SRGB`): linear albedo + `matId = 0`
     - `RT1` (`R8G8B8A8_UNORM`): gloss + 24-bit octahedral world normal
     - `RT2` / `RT3`: dielectric PBR parameters (`f0`, neutral curvature, dry); `RT5` masked
     - `RT4` (`R16G16_FLOAT`): screen-space pixel motion vectors (`prevScreen - currScreen`) computed in `History64` using **separate history buffers** (`prior[]` for the player, `priorPartner[]` for the Duo partner) so DLSS, Frame Generation, and Reflex 2 never suffer vertex-index jitter when Mario equips weapons or toggles Duo.
   - Injects a soft `7×7` terrain-conforming shadow during the **HDR forward `READ_ONLY_DEPTH`** pass (`rt0 = 26` or `10`, `dsvFlags & 1`), which also atomically advances the GPU frame ID for VODKA's 8 D3D12 worker threads.
   - Optimized for ~10,000 draws/frame across 8 threads: zero shared atomic counters on hot draw hooks, precomputed `PassKind`/`eligible` flags in `OMSetRenderTargets` (1-branch bailout on all 4 Draw hooks), compact ~800 B `CmdListState` restored via `_BitScanForward`, lock-free 16,384-entry direct-mapped RTV/DSV descriptor cache, and lock-free double-buffered `Scene64`.

2. **Runtime 1996 N64 Princess Peach Extraction** (`src/rig/peach_rom.cpp`)
   - Decompresses segment `group10` (`0x16D870`) from the user's local `baserom.us.z64` in memory using Nintendo's MIO0 algorithm, decodes 6 RGBA16 textures into row 1 (`y = 64..127`) of the `704×128` atlas, and parses the Fast3D display lists for Peach's 11 articulated body parts (`776` triangles).

3. **Bowser-Spin Live Euphoria Ragdoll & Vehicle Orbiting** (`src/game/sm64_mode.cpp`)
   - Mirrors SM64's `act_holding_bowser` circular Left Stick angular acceleration (`MARIO_ANIM_GRAB_BOWSER` `0xB5` → `HOLDING_BOWSER` `0xB8` → `SWINGING_BOWSER` `0xB6` → `RELEASE_BOWSER` `0xB7`).
   - **NPCs**: clears ped blocking flags and tasks (`clear_ped_tasks(ped, true)`), triggers an authentic live Euphoria ragdoll via an invisible/silent horizontal `ExplosionTag::DirAir (52)` impulse while preserving ped HP, disables collision *only* against Mario (`SET_ENTITY_NO_COLLISION_ENTITY`), and orbits them smoothly using a velocity spring (`set_velocity` only — zero `set_coords`/`set_rotation` overrides, eliminating T-posing and preserving wall/car collisions).
   - **Vehicles & Props**: applies `set_rotation_rad` → `set_coords(orbitPos)` → `set_velocity(tangVel)` in that exact order (in RAGE9, setting rotation after velocity zeros linear momentum) so vehicles cleanly orbit Mario with full world collisions intact.

4. **Script-Thread Native & Raycast Reduction** (`src/game/`)
   - Reduced per-tick overhead from ~220–245 natives/tick and 31 raycasts/tick down to **~25–55 natives/tick** and **5–8 raycasts/tick** while moving (1–2 idle) via weapon/handle/bone caching, round-robin attachment probing, 2-bone crouch queries in armed mode, and `constexpr joaat32` input/bone hashes.

---

## Building from Source & Running Tests

### Build Prerequisites
- **Visual Studio 2022** (Build Tools, Community, Professional, or Enterprise — x64 MSVC C++20)
- **VISE SDK headers** (`vise.hpp`, `vise_game.hpp`, `vise_natives.hpp`) — default path `..\sdk\include`, or set `VISE_SDK_INC`
- **`libsm64` headers & import library** (`libsm64.h`, `sm64.lib`, `sm64.dll`) — default path `..\sm64\src`, or set `SM64_SRC`

### Compile (`Vice64Native.asi` + `test-native.exe`)
```cmd
native-build.cmd
```
- `native-build.cmd` auto-discovers Visual Studio 2022 via `vswhere.exe` and compiles all 24 C++20 translation units in parallel (`/MP /O2 /arch:AVX2 /GL /LTCG`).
- Verify the 4 required DLL exports:
  ```cmd
  dumpbin /EXPORTS Vice64Native.asi
  ```
  Must export `Vice64DepthV1`, `Vice64SceneV2`, `vise_plugin_init`, and `vise_plugin_shutdown`.

### Run the Offline D3D12 & Physics Test Suite
Place your own legal `baserom.us.z64` and `sm64.dll` in `.\Vice64\` (gitignored), then run all 4 GTA VI depth buffer format tests:

```powershell
foreach ($df in 20, 40, 45, 55) {
    .\test-native.exe .\Vice64 $df
    if ($LASTEXITCODE -ne 0) { throw "Failed df=$df" }
}
```
This validates SM64 physics, swimming, 15-part rig, steering/weapon IK, 3D N64 weapons & bags, 1996 Peach MIO0 extraction, 1,528-tri Duo rendering, shuffle-bag audio, Peach voice muting, motion-vector reprojection, D3D12 G-buffer + depth + shadow + standalone hook rendering, and the Duo microbenchmark — **all without needing to launch GTA VI**.

### Build a Distributable Release ZIP (ROM-Free)
```powershell
powershell -ExecutionPolicy Bypass -File .\installer\build-release.ps1
```
Generates `release\Vice64-0.9.0-VODKA\`, `release\Vice64-0.9.0-VODKA.zip`, and `release\SHA256SUMS.txt` (with a hard safety abort if any `.z64`/`.v64`/`.n64` file is ever detected).

---

## How to Contribute & Open a Pull Request

Pull requests are very welcome! Whether you want to fix an edge case, add customizable keybindings, extract more N64 models from the ROM, or improve physics/camera polish, here is the workflow:

1. **Fork** the repository and create a feature branch (`git checkout -b feat/my-improvement`).
2. Keep changes scoped and respect the strict **layer boundaries**:
   - `src/core/`, `src/audio/`, `src/rig/`, `src/sim/` must never include D3D12 or VISE headers.
   - `src/render/` must never include VISE headers (keeps `test-native.exe` 100% offline-testable).
3. **Compile cleanly** with `native-build.cmd` (zero warnings under `/W4` on touched files).
4. **Run all 4 offline D3D12 test passes** (`test-native.exe .\Vice64 <20|40|45|55>` → `EXIT=0`) and add assertions in `test-native.cpp` for any new rendering, rig, or simulation logic.
5. **Double-check `git status`** before pushing — never commit compiled binaries (`.asi`, `.dll`, `.exe`), logs, personal paths, or any Nintendo ROM files.
6. **Open a Pull Request** describing what changed, why, and how you tested it (both offline `test-native.exe` and in-game on VODKA 0.7.7+ if applicable).

### Great Ideas for Contributions
- Additional N64 characters or hats extracted at runtime from the US SM64 ROM (e.g., Wing Cap, Metal Cap, Vanish Cap shaders in the G-buffer!).
- Extra N64-styled melee/heavy weapon meshes or custom vehicle horn SFX.
- Dynamic camera framing during Bowser-Spin throws and smoother transition blending.
- In-game ImGui / overlay tuning menu on top of `tune.cfg`.

---

## GTA VI `1.0.2.1` Native ABI & RAGE9 Safety Rules

If you touch `src/game/`, keep these binary-verified `1.0.2.1` invariants in mind:

1. **Never guess a GTA VI `1.0.2.1` native ABI**: always verify via `vise_game.hpp` or disassemble the target native before calling it:
   - `NativeHandle` is **16 bytes**; `TASK::CLEAR_PED_TASKS_IMMEDIATELY` takes **4 stack cells**.
   - `PLAYER::GET_PLAYER_GROUP` does **not** return a `CPedGroup` handle — use `PED::GET_PED_GROUP_INDEX`.
2. **Known RAGE9 / `1.0.2.1` crash & lock traps**:
   - **Door mutex deadlock**: `OBJECT::_GET_DOOR_FROM_ENTITY` acquires global mutex `0x14AAD44E0` and null-dereferences non-door `CObject`s; VISE SEH skips unlocking the mutex, stalling the main thread into a watchdog crash. **Always guard it with `OBJECT::_IS_PROP_A_DOOR` first.**
   - **Door script pinning**: never call `OBJECT::_SET_DOOR_OPEN_RATIO(..., 0.0f)` to close/swing doors (it sets `[door+0x100] = 2`, locking buildings shut). Use `OBJECT::_START_DOOR_SWING_AWAY_FROM_POSITION(doorH, 1.0f, false, pos)`.
   - **Never call `CAMERA::_TRIGGER_CINEMATIC_CAM_EXIT`** (it toggles cinematic camera ON).
   - **Never call `TASK::TASK_CLIMB_LADDER` on land** (teleports the ped to the nearest block ladder).
   - **Do not call `AUDIO::STOP_CURRENT_PLAYING_SPEECH` by default** (destroys GTA VI subtitles).
   - **Keep `depth=off` by default** (a separate Z-prepass causes dark silhouettes under DXR indoor lighting; atomic G-buffer depth writes are flicker-free).

---

## Legal Notice & Licenses

- **No Nintendo ROM or copyrighted Super Mario 64 / GTA VI game assets are included in this repository or in any release.** Users must provide their own legally obtained copy of *Super Mario 64 (USA)*.
- **`libsm64`**: **CC0 1.0 Universal** — see [`licenses/LICENSE-libsm64.md`](licenses/LICENSE-libsm64.md).
- **VISE Runtime**: **MIT License** — see [`licenses/LICENSE-VISE-MIT.txt`](licenses/LICENSE-VISE-MIT.txt).
- **VODKA** is used completely stock with zero binary patches.
