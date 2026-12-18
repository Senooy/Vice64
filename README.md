<div align="center">

# Vice64

**Play Super Mario 64 (`libsm64`) & Original 1996 N64 Princess Peach natively inside GTA VI on VODKA 0.7.7+**

![Version](https://img.shields.io/badge/version-0.9.0-red?style=for-the-badge)
![Platform](https://img.shields.io/badge/platform-Windows%20x64-0078D6?style=for-the-badge)
![Runner](https://img.shields.io/badge/VODKA-0.7.7%2B%20(stock)-success?style=for-the-badge)
![API](https://img.shields.io/badge/Direct3D%2012-Standalone%20Hook-8A2BE2?style=for-the-badge)
![Performance](https://img.shields.io/badge/Duo%20Frame%20Cost-~31%20%C2%B5s-brightgreen?style=for-the-badge)

*Full Story Mode playable from A to Z • Simultaneous Duo (Mario + Peach) • 100% unmodified `vodka.exe`*

</div>

---

## Sommaire

- [Aperçu & Fonctionnalités](#aperçu--fonctionnalités)
- [Installation rapide (1 clic — VODKA 0.7.7+)](#installation-rapide-1-clic--vodka-077)
- [Installation manuelle](#installation-manuelle)
- [Commandes en jeu](#commandes-en-jeu)
- [Réglages en direct (`tune.cfg`)](#réglages-en-direct-tunecfg)
- [Dépannage & Désinstallation](#dépannage--désinstallation)
- [Architecture & Guide Contributeur](#architecture--guide-contributeur)
  - [Structure du projet](#structure-du-projet)
  - [Comment fonctionne Vice64 sous le capot](#comment-fonctionne-vice64-sous-le-capot)
  - [Compiler & lancer la suite de tests D3D12](#compiler--lancer-la-suite-de-tests-d3d12)
  - [Règles de contribution & ABI GTA VI 1.0.2.1](#règles-de-contribution--abi-gta-vi-1021)
- [Mention légale & Licences](#mention-légale--licences)

---

## Aperçu & Fonctionnalités

**Vice64** est un plugin natif C++20 (`.asi` pour **VISE**) qui intègre la vraie physique **Super Mario 64** (`libsm64`) et les modèles N64 authentiques directement dans le moteur de rendu différé (G-buffer Direct3D 12) de **GTA VI**, sans aucune modification de `vodka.exe` ni des archives du jeu.

- **Mouvements & physique Super Mario 64 authentiques** : triple saut, long jump, backflip, plongeon, nage, combat SM64 (poings, coups de pied, charge au sol, Goomba stomp), BLJ turbo, ouverture fluide des portes déverrouillées et surf sur les véhicules.
- **Duo simultané Mario + Princesse Peach N64 1996 (`duo=on`)** :
  - **Jason** devient **Mario 64** ; **Lucia** devient la **Princesse Peach originale de 1996** (776 triangles + 6 textures RGBA16 extraites à chaud depuis ta propre ROM US SM64 — aucun asset Nintendo distribué).
  - En mission, en balade, en voiture (conducteur + passager), en cinématique ou en Mode Photo, **les deux personnages s'affichent simultanément** dans le même draw call D3D12.
- **Système complet d'armes, véhicules & histoire A-à-Z** :
  - Rig 15 parties recalé sur le squelette GTA VI avec **armes 3D style N64** (pistolet, SMG, fusil à pompe, fusil d'assaut, sniper, lance-roquettes, Molotov, grenade, bombe collante, couteau, batte), armes dans le dos et jusqu'à **2 sacs de braquage N64**.
  - Conduite avec **IK 2-os sur le volant**, interactions sociales **L2** (Saluer/Narguer), mini-jeux (coffres, cloneur de clés), couverture, échelles, cinématiques & intro.
- **Audio & sous-titres préservés** :
  - Synthétiseur audio N64 32 kHz stéréo issu de la ROM, répliques de Mario en *shuffle-bag* anti-répétition avec **100 % des sous-titres GTA VI conservés** (`voice_cut=off`).
  - Quand tu contrôles **Princesse Peach (Lucia)**, la voix de Mario est automatiquement coupée pour qu'elle garde **sa voix native**.
- **Rendu D3D12 natif compatible DLSS / Frame Generation / Reflex 2** :
  - Écrit directement dans le G-buffer GTA VI (albédo, normales octaédriques 24-bit, matériaux PBR, **motion vectors `RT4` indépendants** pour Mario et Peach) + ombre portée dynamique adaptée à l'heure du jeu.
  - Ultra-léger : **~31 µs/frame** sur une scène Duo complète (1 528 triangles), soit **< 0,2 %** d'une frame 60 FPS.

---

## Installation rapide (1 clic — VODKA 0.7.7+)

### Prérequis
1. **GTA VI (build 1.0.2.1)** fonctionnel sous **VODKA 0.7.7+** (aucune modification de `vodka.exe` requise).
2. Ta propre **ROM légale Super Mario 64 (USA)** (`8 388 608` octets).
   - Formats acceptés : `.z64`, `.v64` ou `.n64` — l'installeur convertit automatiquement `.v64`/`.n64` en `.z64` et vérifie le SHA-256 (`17ce077343c6133f8c9f2d6d6d9a4ab62c8cd2aa57c40aea1f490b4c8bb21d91`).

### Installation en 3 étapes
1. Télécharge et **extrais entièrement** l'archive `Vice64-0.9.0-VODKA.zip` (clic droit → *Extraire tout…*).
2. Double-clique sur **`Install-Vice64.cmd`** :
   - Détecte automatiquement ton dossier **VODKA** (`%APPDATA%\app.skuza.vodka\launcher-config.json` ou `%LOCALAPPDATA%\VODKA`).
   - Installe le cœur minimal **VISE 0.4.0** si tu ne l'as pas déjà (ou coexiste proprement avec ton VISE existant sans écraser tes plugins ni ton `vise.ini`).
   - Installe **`mods\vise_bootstrap.dll`** (qui permet à VISE de se charger même depuis le bouton **Play** du launcher VODKA 0.7.7) et **`plugins\Vice64.asi`**.
   - Te demande de sélectionner (ou glisser-déposer) ta ROM US Super Mario 64.
3. Lance **GTA VI** depuis le **launcher VODKA** normalement, puis appuie sur **`F3`** (clavier) ou **`R3 + Flèche Gauche`** (manette) en jeu !

> [!TIP]
> Dans le launcher **VODKA 0.7.7 → onglet Mods**, tu verras **VISE** et **`Vice64.asi`** avec un interrupteur 1-clic pour les activer/désactiver proprement (et `mods\vise_bootstrap.dll` respecte automatiquement l'interrupteur VISE OFF).

---

## Installation manuelle

Si tu préfères tout placer à la main dans ton dossier VODKA (par défaut `%LOCALAPPDATA%\VODKA\`) :

```text
<VODKA>/
├── vodka.exe                          # Stock, non modifié
├── vise_core.dll                      # Cœur VISE 0.4.0
├── xinput1_4.dll                      # Proxy VISE (lancement CLI + détection launcher)
├── vise.ini                           # Config VISE
├── profiles/
│   ├── 1.0.2.1.json                   # Profil PE GTA VI 1.0.2.1
│   └── natives.1.0.2.1.json           # Table des natives 1.0.2.1
├── mods/
│   └── vise_bootstrap.dll             # Charge VISE en chemin absolu (contourne PreferSystem32)
└── plugins/
    ├── Vice64.asi                     # Plugin Vice64
    └── Vice64/
        ├── sm64.dll                   # Moteur libsm64
        ├── tune.cfg                   # Réglages en direct
        └── baserom.us.z64             # Ta ROM légale US SM64 (fournie par toi)
```

---

## Commandes en jeu

| Action | DualSense / Xbox | Clavier (AZERTY / QWERTY) |
| :--- | :--- | :--- |
| **Activer / Désactiver Vice64** | Maintenir **R3** + **Flèche Gauche** | **`F3`** |
| **Déplacement** | Stick gauche | `Z Q S D` / `W A S D` |
| **Sauter / Nager** | **Croix** / **A** | `Espace` |
| **Coup de poing / Plongeon** | **Carré** / **X** | `J` / `F` |
| **S'accroupir SM64 / Long Jump / Charge au sol** | **R1** / **RB** | `Ctrl gauche` |
| **BLJ Turbo (test direct)** | **L3** | `B` |
| **Sortir / Ranger une arme (instantané)** | Tap **L1** / **LB** (ou roue d'armes) | `Tab` |
| **Viser / Interactions PNJ (Saluer, Narguer)** | **L2** / **LT** | Clic droit |
| **Monter en voiture / Interagir / Coffre / Butin** | **Triangle** / **Y** | `E` / `F` |
| **Se mettre à couvert** | **Rond** / **B** (armé) | `Q` / `E` |
| **Attraper & faire tourner façon Bowser** | **R2** / **RT** + tourner le stick gauche (relâcher **R2** ou **Carré** pour lancer) | `Clic gauche` + tourner `ZQSD` |

---

## Réglages en direct (`tune.cfg`)

Modifie `<VODKA>\plugins\Vice64\tune.cfg` pendant que le jeu tourne : les changements sont rechargés automatiquement toutes les `0,5 s` (dès que le `mtime` du fichier change) sans redémarrer GTA VI.

| Clé | Valeurs | Défaut | Effet |
| :--- | :--- | :---: | :--- |
| `char` | `auto` \| `mario` \| `peach` | `auto` | `auto` : Jason = Mario 64, Lucia = Princesse Peach N64 |
| `duo` | `on` \| `off` | `on` | Affiche Mario **et** Princesse Peach simultanément en duo |
| `auto_start` | `off` \| `on` | `off` | Active Vice64 dès la 1re frame (idéal Nouvelle Partie / Intro / Trailer) |
| `voice_cut` | `off` \| `ambient` \| `all` | `off` | `off` conserve 100 % des sous-titres GTA VI |
| `vol` | `0.0` .. `1.0` | `0.75` | Volume du synthétiseur audio SM64 (coupé auto sur Peach) |
| `cam` | `centered` \| `gta` | `centered` | Caméra reculée centrée sur Mario ou caméra native GTA VI |
| `cam_dist` / `cam_h` | mètres | `5.60` / `1.15` | Distance et hauteur de la caméra à pied |
| `cam_aim_dist` / `cam_aim_h` / `cam_aim_right` | mètres | `4.15` / `1.36` / `0.68` | Cadrage de la caméra en visée armée |
| `hide_mode` | `smart` \| `alpha` \| `hidden` | `smart` | `smart` retire le ped du BVH DXR (0 flicker intérieur) + `alpha=0` en L2 |
| `multipass` | `off` \| `on` | `off` | `off` = 1 seul draw G-buffer/frame (recommandé, 0 duplication + 9,5× moins de draws) |
| `rig` | `auto` \| `always` \| `off` | `auto` | `auto` : SM64 à pied/nage, Rig 15 parties pour armes, véhicules, cinématiques |
| `veh_ik` / `veh_lag` / `veh_scale` | `on`/`off`, float | `on` / `1.00` / `0.86` | Mains sur le volant, compensation caméra en vitesse, échelle en voiture |

---

## Dépannage & Désinstallation

- **Rien ne se passe quand j'appuie sur `F3`** :
  1. Vérifie `<VODKA>\vise.log` (confirme que VISE a chargé `Vice64.asi`) et `<VODKA>\plugins\Vice64\native.log` (indique la raison exacte si `baserom.us.z64` est absente ou a un mauvais SHA-256).
  2. Vérifie dans **VODKA Launcher → Mods** que **Native mods** (`vise_bootstrap.dll`) et **VISE** (`Vice64.asi`) sont bien activés.
- **Pourquoi `mods\vise_bootstrap.dll` est-il nécessaire sur VODKA 0.7.7 ?**
  Le launcher Tauri/WebView2 de VODKA 0.7.7 hérite de la stratégie Windows `ProcessImageLoadPolicy: PreferSystem32=True`, ce qui fait charger `System32\xinput1_4.dll` au lieu du proxy VISE local. Le dossier `mods\` de VODKA charge les `.dll` par chemin absolu (jamais détourné par `PreferSystem32` ni par `ViceHook.dll`), tout en respectant l'interrupteur VISE OFF du launcher.
- **Désinstallation en 1 clic** : double-clique sur **`Uninstall-Vice64.cmd`** (lit `.vice64-install-manifest.json`, propose de garder ou supprimer ta ROM, et ne touche jamais à `vodka.exe`, tes sauvegardes ou tes autres mods).

---

## Architecture & Guide Contributeur

### Structure du projet

Le projet suit un **DAG strictement acyclique** (`core` → `audio` / `rig` / `sim` → `render` → `game`), compilé en **24 unités de compilation C++20** avec zéro état global lâche (tout est possédé par `Vice64Runtime`) :

```text
work/vice64/
├── src/
│   ├── core/                    # Aucune dépendance D3D12 ou VISE
│   │   ├── math.h               # V, Basis, makeBasis, wrapPi, lerpAngle, worldToSm64/sm64ToWorld, constexpr joaat32
│   │   ├── log.h / .cpp         # Logging horodaté thread-safe + dataDir dynamique (GetModuleHandleExW)
│   │   ├── config.h / .cpp      # TuneConfig (atomics) + reloadIfChanged() basé sur GetFileAttributesExW mtime
│   │   └── input.h / .cpp       # DualSense/winmm + XInput (poll uniquement les slots actifs de xiMask_) + clavier
│   ├── audio/
│   │   ├── shuffle_bag.h        # ShuffleBag<N> générique Fisher-Yates anti-répétition
│   │   └── audio_engine.h/.cpp  # waveOut 32 kHz stéréo SM64 + mute instantané pour Princesse Peach
│   ├── rig/
│   │   ├── peach_rom.h / .cpp   # Décompresseur Nintendo MIO0 (group10 @ 0x16D870) + parseur Fast3D + 6 RGBA16
│   │   ├── rig_types.h          # 15 slices Mario, 16 tags SKEL_* RAGE9, GtaPose, AttachFrame, WepKind, CarriedWeapons
│   │   ├── skeleton_rig.h/.cpp  # Capture A-pose, IK 2-os bras/jambes, emitters Mario/Peach précalculés par partie
│   │   └── weapon_meshes.h/.cpp # Animateur procédural armé + 11 armes 3D N64 + 2 sacs de braquage
│   ├── sim/
│   │   ├── sim_types.h          # SimFrame + constantes d'actions/animations SM64
│   │   └── sm64_sim.h / .cpp    # Pont libsm64, vérif SHA-256 ROM (BCrypt), savePrevPose() zéro-copie (pointer swap)
│   ├── render/                  # Aucune dépendance VISE (testable 100% hors-ligne!)
│   │   ├── scene_types.h        # Vertex64 (52 B), ShadowVert64 (24 B), Scene64, History64 (8 B/Projection)
│   │   ├── depth_probe.h / .cpp # Requête d'occlusion D3D12 + Marker COM pour validation visibilité
│   │   ├── gpu_pipeline.h/.cpp  # HLSL G-buffer (6 RTs) & ombre, 10 PSOs, UploadRing64 (32 slots), Prewarm threadpool
│   │   ├── scene_renderer.h/.cpp# Double-buffer Scene64 lock-free, grille d'ombre 7x7, History64 1-div/sommet
│   │   ├── d3d12_hook.h / .cpp  # Hook COM vtable + IAT D3D12CreateDevice optimisé x10 (cache RTV/DSV lock-free 16k)
│   │   └── exports.cpp          # Exports C Vice64SceneV2 / Vice64DepthV1 (compatibilité host-bridge & tests)
│   └── game/                    # Couche d'intégration GTA VI 1.0.2.1 (VISE SDK)
│       ├── game_types.h         # Aliases VISE, hashes INPUT_* constexpr, PedPoseCache (headAxis caché)
│       ├── world_probe.h / .cpp # Raycasts sol/eau/soleil, DoorTracker, queryGtaPoseForPed, queryPedCrouchHeights (2 os)
│       ├── ped_visual.h / .cpp  # Dirty-tracking visibilité ped + PedWeaponTracker unifié joueur/partenaire
│       ├── camera.h / .cpp      # Caméra centrée reculée (G::Freecam + wall-collision + dismiss idle cam)
│       ├── combat.h / .cpp      # HitCooldown + attaques SM64 (poing, ground pound, stomp)
│       ├── voice_swap.h / .cpp  # Détection dialogue GTA VI throttled + préservation sous-titres
│       ├── partner_duo.h / .cpp # Détection partenaire (PLAYER::_GET_PARTNER_PED / CPedGroup / véhicule) + append 60 FPS
│       ├── vehicle_mode.h/.cpp  # Conduite, IK volant, compensation 1-frame caméra, sortie propre sans TP
│       ├── rig_mode.h / .cpp    # Switch L1 instantané, déclencheurs rig/interactions/échelles, rendu armé/rig
│       ├── sm64_mode.h / .cpp   # Boucle SM64 30 Hz + raycasts réduits x5–x15 + couverture + BLJ + surf véhicule
│       └── plugin.h / .cpp      # Vice64Runtime, orchestrateur onTick(), VISE_PLUGIN_ENTRY / SHUTDOWN
├── installer/
│   ├── Install-Vice64.cmd       # Installeur 1-clic hybride batch + PowerShell 5.1 (auto-détection + byteswap ROM)
│   ├── Uninstall-Vice64.cmd     # Désinstalleur propre basé sur manifeste
│   ├── build-release.ps1        # Génère vise_bootstrap.dll + dossier + ZIP sans ROM + SHA256SUMS.txt
│   └── README.txt               # Notice utilisateur embarquée dans le ZIP
├── vise_bootstrap.cpp           # Chargeur VISE pour VODKA 0.7.7+ mods\vise_bootstrap.dll
├── test-native.cpp              # Suite de tests D3D12 hors-ligne (80+ assertions) + microbenchmark Duo
├── native-build.cmd             # Build MSVC C++20 parallèle (/MP /arch:AVX2 /GL /LTCG)
├── sm64.def                     # Export definitions pour sm64.lib (delay-load)
└── tune.cfg                     # Configuration par défaut
```

---

### Comment fonctionne Vice64 sous le capot

1. **Rendu D3D12 autonome sur `vodka.exe` non modifié** (`src/render/d3d12_hook.cpp` & `gpu_pipeline.cpp`) :
   - Intercepte `ID3D12Device` / `ID3D12GraphicsCommandList` par patching de vtable COM (plus IAT `D3D12CreateDevice` + fallback `D3D12Core.dll` en chargement tardif).
   - Détecte la passe G-buffer GTA VI (`6 RTs : 29/28/28/28/34/28`, Reversed-Z `GREATER_EQUAL`) et écrit directement :
     - `RT0` (`R8G8B8A8_UNORM_SRGB`) : albédo linéaire + `matId = 0`
     - `RT1` (`R8G8B8A8_UNORM`) : gloss + normale monde octaédrique 24-bit
     - `RT2` / `RT3` : paramètres PBR diélectriques (`f0`, courbure neutre, dry) ; `RT5` masqué
     - `RT4` (`R16G16_FLOAT`) : vecteurs de mouvement en pixels (`prevScreen - currScreen`) calculés dans `History64` avec **deux tampons séparés** (`prior[]` pour le joueur, `priorPartner[]` pour le partenaire Duo) afin que DLSS / Frame Generation / Reflex 2 ne subissent aucun décalage d'index quand Mario tire ou change d'arme.
   - Injecte l'ombre portée douce (`7×7` grille conforme au relief) dans la passe **HDR forward `READ_ONLY_DEPTH`** (`rt0 = 26` ou `10`, `dsvFlags & 1`), ce qui arme aussi de façon atomique l'incrément d'ID de frame GPU pour la frame suivante (empêchant toute désynchronisation entre les 8 worker threads D3D12 de VODKA).
2. **Hot path D3D12 optimisé pour ~10 000 draws/frame sur 8 threads** :
   - Zéro compteur atomique partagé dans les hooks chauds ; `PassKind` et `eligible` précalculés une seule fois dans `OMSetRenderTargets` / `RSSetViewports` / `RSSetScissorRects` → bailout 1-branche sur les 4 hooks Draw.
   - `CmdListState` compact (~800 B, bitmasks `rootMask` / `constMask`, restauration par `_BitScanForward`), cache RTV/DSV **lock-free** direct-mapped 16 384 entrées (empaqueté sur `uint64_t`), cache MRU 4 slots `thread_local` par worker, double-buffer `Scene64` lock-free entre le thread script et les worker threads GPU.
3. **Extraction live de Princesse Peach 1996** (`src/rig/peach_rom.cpp`) :
   - Décompresse le segment `group10` (`0x16D870`) de `baserom.us.z64` en mémoire via MIO0, décode les 6 textures RGBA16 dans la rangée 1 (`y = 64..127`) de l'atlas `704×128`, et parse les display lists Fast3D des 11 membres articulés (`776` triangles).
4. **Optimisation du script thread GTA VI** (`src/game/`) :
   - Réduction de ~220–245 natives/tick à ~25–55 natives/tick et de 31 raycasts/tick à 5–8 en mouvement (1–2 à l'arrêt) via caches handles/armes/os, round-robin des attach-points, 2 os seulement en mode Armé, et `constexpr joaat32` sur tous les noms d'inputs/os.

---

### Compiler & lancer la suite de tests D3D12

#### Prérequis de build
- **Visual Studio 2022 Build Tools** (x64, MSVC C++20)
- Headers **VISE SDK** dans `..\sdk\include` (`vise.hpp`, `vise_game.hpp`, `vise_natives.hpp`)
- Headers & import lib **`libsm64`** dans `..\sm64\src` (`libsm64.h`) + `sm64.lib` / `sm64.dll`

#### Compilation (`Vice64Native.asi` + `test-native.exe`)
```cmd
native-build.cmd
```
Sorties générées :
- `Vice64Native.asi` — vérifiable avec `dumpbin /EXPORTS Vice64Native.asi` (doit exporter exactement `Vice64DepthV1`, `Vice64SceneV2`, `vise_plugin_init`, `vise_plugin_shutdown`).
- `test-native.exe` — suite de tests autonome (physique SM64, nage, rig 15 parties, IK volant/arme, armes/throwables/sacs N64, Peach ROM 1996, Duo 1 528 tris, shuffle-bag, mute Peach, reprojection MV, rendu D3D12 G-buffer + depth + shadow + hook standalone, et microbenchmark).

#### Lancer la validation D3D12 hors-ligne (sur les 4 formats depth buffer)
```powershell
foreach ($df in 20, 40, 45, 55) {
    .\test-native.exe .\Vice64 $df
    if ($LASTEXITCODE -ne 0) { throw "Failed df=$df" }
}
```

#### Générer le package release distributable (sans ROM)
```powershell
powershell -ExecutionPolicy Bypass -File .\installer\build-release.ps1
```
Assemble `outputs\Vice64-Release\Vice64-0.9.0-VODKA\` + `Vice64-0.9.0-VODKA.zip` + `SHA256SUMS.txt` (avec garde-fou automatique interdisant toute présence de `.z64`/`.v64`/`.n64`).

---

### Règles de contribution & ABI GTA VI 1.0.2.1

Si tu contribues à Vice64, garde ces invariants essentiels en tête :

1. **Ne jamais deviner l'ABI d'une native GTA VI 1.0.2.1** : toujours vérifier via `vise_game.hpp` ou désassembler la native dans `game_scarlett_master.exe` avant de l'appeler (ex. les handles `NativeHandle` font **16 octets**, `TASK::CLEAR_PED_TASKS_IMMEDIATELY` prend **4 cellules**, `PLAYER::GET_PLAYER_GROUP` ne renvoie **pas** un `CPedGroup` → utiliser `PED::GET_PED_GROUP_INDEX`).
2. **Respecter les pièges connus du moteur RAGE9** :
   - Ne jamais appeler `CAMERA::_TRIGGER_CINEMATIC_CAM_EXIT` (toggle la caméra cinématique ON).
   - Ne jamais appeler `TASK::TASK_CLIMB_LADDER` sur terre (téléporte le ped vers l'échelle lointaine du bloc).
   - Ne pas appeler `AUDIO::STOP_CURRENT_PLAYING_SPEECH` par défaut (détruit l'affichage des sous-titres GTA VI).
   - Ne pas réactiver `depth=on` par défaut (le Z-prepass séparé crée des silhouettes noires sous l'éclairage intérieur DXR ; `depth=off` + G-buffer atomique est sans artefact).
3. **Maintenir l'isolation des couches** : `src/render/` ne doit jamais inclure les headers VISE, et `src/rig/` / `src/audio/` ne doivent inclure ni D3D12 ni VISE.
4. **Tests obligatoires avant PR** : `native-build.cmd` sans warning + `test-native.exe` à `EXIT=0` sur `df ∈ {20, 40, 45, 55}` + zéro fichier ROM ou binaire compilé dans le diff Git.

---

## Mention légale & Licences

- **Aucune ROM Nintendo ni aucun asset propriétaire de Super Mario 64 ou GTA VI n'est inclus dans ce dépôt ou dans les releases.** L'utilisateur doit fournir sa propre copie légale de *Super Mario 64 (USA)*.
- **`libsm64`** : licence **CC0 1.0 Universal** (voir [`licenses/LICENSE-libsm64.md`](licenses/LICENSE-libsm64.md)).
- **VISE Runtime** : licence **MIT** (voir [`licenses/LICENSE-VISE-MIT.txt`](licenses/LICENSE-VISE-MIT.txt)).
- **VODKA** est utilisé tel quel, sans aucun patch binaire.
