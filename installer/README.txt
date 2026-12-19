================================================================================
  VICE64 v0.9.0 - Super Mario 64 & Princess Peach for GTA VI (VODKA 0.7.7+)
================================================================================

  Standalone C++20 VISE plugin (.asi) that brings authentic Super Mario 64
  physics (libsm64), Mario, and Original 1996 N64 Princess Peach (simultaneous
  Duo!) directly into GTA VI on stock VODKA 0.7.7+ — with native Direct3D 12
  rendering, SM64 audio, 3D N64 weapons, vehicle driving, and Bowser-Spin throws.

--------------------------------------------------------------------------------
  3-STEP 1-CLICK INSTALLATION
--------------------------------------------------------------------------------

  1. EXTRACT THE ZIP
     Right-click "Vice64-0.9.0-VODKA.zip" -> "Extract All...".
     (Do NOT run the installer directly from inside the ZIP archive.)

  2. RUN THE INSTALLER
     Double-click "Install-Vice64.cmd":
     - Automatically detects your VODKA 0.7.7+ folder.
     - Safely coexists with an existing VISE 0.4.0 installation (or installs the
       minimal VISE core if you don't have it yet).
     - Prompts you to select your own legally obtained Super Mario 64 (US) ROM.
       Tip: you can also drop your ROM (.z64, .v64, or .n64) next to
       "Install-Vice64.cmd" before running it — it is auto-detected, byteswapped
       to .z64, and SHA-256 verified automatically!

  3. PLAY!
     Launch GTA VI normally from the VODKA Launcher (or CLI).
     Once in-game, press:
       - Keyboard   : F3
       - Controller : Hold R3 + D-Pad Left (DualSense & Xbox)
     Press the same shortcut again at any time to switch back to the default ped.

--------------------------------------------------------------------------------
  CONTROLS (DUALSENSE / XBOX / KEYBOARD & MOUSE - AUTO QWERTY & AZERTY)
--------------------------------------------------------------------------------

  Action                          | DualSense           | Xbox               | Keyboard & Mouse
  --------------------------------+---------------------+--------------------+------------------------
  Toggle Vice64 On / Off          | Hold R3 + D-Pad Left| Hold RS + D-Pad L  | F3
  Show / Hide Controls Overlay    | -                   | -                  | F4 (anytime!)
  Move                            | Left Stick          | Left Stick         | WASD (QWERTY) / ZQSD (AZERTY)
  Slow Walk / Tiptoe (SM64)       | Tilt Left Stick     | Tilt Left Stick    | Hold Left Alt + Move
  Camera                          | Right Stick         | Right Stick        | Mouse
  Jump (Double / Triple / Swim)   | Cross (X)           | A                  | Space
  Punch / Kick / Dive (SM64)      | Square              | X                  | Left Click (or J)
  SM64 Crouch / Long Jump /       | R1                  | RB                 | Left Ctrl
    Ground Pound / BLJ            |                     |                    |
  Bowser-Spin Grab & Throw (SM64) | Hold/Tap R2 + spin  | Hold/Tap RT + spin | Hold/Tap G (or MMB) +
    (NPCs with live ragdoll &     | Left Stick; release | Left Stick; release| Mouse swipe / WASD;
     vehicles!)                   | R2 or Square to toss| RT or X to toss    | release G / LMB to toss
  Instant BLJ Turbo Test          | L3                  | LS                 | B
  Draw / Holster Weapon (instant) | Tap L1 (or hold)    | Tap LB (or hold)   | Tab
  Aim / NPC Social Lock-On        | L2                  | LT                 | Right Click
  Enter Vehicle / Loot / Interact | Triangle            | Y                  | F (+ E context)
  Take Wall Cover                 | Circle (O)          | B                  | Q (QWERTY) / A (AZERTY)
  Native GTA VI Crouch (armed)    | Circle (O)          | B                  | C
  Recenter Camera Behind Mario    | R3 (short tap)      | RS (short tap)     | R

  Note: Keyboard layout auto-adapts to QWERTY, AZERTY, and QWERTZ via Windows
  physical scan codes (kb_layout=auto). Every keyboard & mouse key can be
  rebound live in plugins\Vice64\tune.cfg (key_jump, key_punch, key_bowser, ...).
  DualSense (USB & Bluetooth) and Xbox/XInput controllers work out of the box.

--------------------------------------------------------------------------------
  SIMULTANEOUS MARIO + PRINCESS PEACH DUO (N64 1996)
--------------------------------------------------------------------------------

  Vice64 extracts both Mario AND the original 1996 N64 Princess Peach model &
  textures on the fly from your local Super Mario 64 (US) ROM:

    - char=auto (default):
        Jason = Mario 64  |  Lucia = Original 1996 N64 Princess Peach
    - duo=on (default):
        Whenever Jason and Lucia are together (free roam, missions, vehicles,
        cutscenes, Photo Mode), Mario AND Princess Peach render simultaneously!
    - You can also force "char=mario" or "char=peach" in tune.cfg.
    - When playing as Princess Peach (Lucia), Mario's voicelines are muted so
      she keeps her native voice.

--------------------------------------------------------------------------------
  LIVE CONFIGURATION (tune.cfg)
--------------------------------------------------------------------------------

  File      : <VODKA>\plugins\Vice64\tune.cfg
  Reference : <VODKA>\plugins\Vice64\tune.cfg.default

  Edits to "tune.cfg" hot-reload automatically every 0.5 seconds while GTA VI
  is running! Upgrading Vice64 never overwrites your personal "tune.cfg" (only
  "tune.cfg.default" is refreshed).

  Main options:
    char=auto       (auto | mario | peach)
    duo=on          (on | off: simultaneous Mario + Peach Duo)
    auto_start=off  (on to activate on frame 1 of New Game / Intro)
    auto_update=on  (on | off: silent SHA-256-verified auto-updates on next launch)
    voice_cut=off   (off | ambient | all: Mario voices & GTA VI subtitles)
    cam=centered    (centered | gta: centered pulled-back camera)
    cam_dist=5.60   (on-foot camera distance in meters)
    rig=auto        (auto | always | off: 15-part rig & 3D N64 weapons)
    veh_ik=on       (on | off: 2-bone steering wheel hand IK in vehicles)

--------------------------------------------------------------------------------
  TROUBLESHOOTING
--------------------------------------------------------------------------------

  * "Invalid ROM / SHA-256 mismatch":
    Only the Super Mario 64 (USA) ROM (8,388,608 bytes) is supported.
    Expected SHA-256 after .z64 conversion:
      17CE077343C6133F8C9F2D6D6D9A4AB62C8CD2AA57C40AEA1F490B4C8BB21D91
    EUR/PAL, JP, Shindou, or ROM hacks will not work.

  * Nothing happens when I press F3 in-game:
    1. Open VODKA Launcher -> Mods and confirm both VISE and Vice64.asi are
       enabled (if xinput1_4.dll is renamed to .off/.disabled,
       mods\vise_bootstrap.dll intentionally stays dormant to respect your
       VODKA toggle).
    2. Confirm <VODKA>\plugins\Vice64\baserom.us.z64 exists.
    3. Check the logs: <VODKA>\vise.log and <VODKA>\plugins\Vice64\native.log.

  * File locked error during install:
    Close vodka.exe completely, then re-run Install-Vice64.cmd.

  * Command-line (CLI) usage:
    Install-Vice64.cmd /install -VodkaDir "C:\Path\To\VODKA" -RomPath "C:\sm64.z64"
    Install-Vice64.cmd /uninstall -VodkaDir "C:\Path\To\VODKA"

--------------------------------------------------------------------------------
  CLEAN 1-CLICK UNINSTALL
--------------------------------------------------------------------------------

  Close vodka.exe, then double-click "Uninstall-Vice64.cmd"
  (or run "Install-Vice64.cmd /uninstall").

  - Removes only files tracked in .vice64-install-manifest.json.
  - Asks whether you want to keep or delete your "baserom.us.z64" ROM.
  - Preserves VISE if it was pre-installed or if you have other .asi plugins.
  - Never touches vodka.exe or your GTA VI save files.

--------------------------------------------------------------------------------
  LEGAL NOTICE
--------------------------------------------------------------------------------

  No Nintendo ROM or copyrighted game assets are included in this archive.
  You must supply your own legally obtained Super Mario 64 (US) ROM.
  Third-party licenses (libsm64 CC0, VISE MIT) are included in the "licenses\"
  folder.
================================================================================
