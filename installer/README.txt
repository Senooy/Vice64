================================================================================
  VICE64 v0.9.0 - Super Mario 64 & Princesse Peach dans GTA VI (VODKA 0.7.7)
================================================================================

  Mod VISE autonome (.asi) permettant de jouer Mario 64 (et Princesse Peach
  N64 1996 en Duo !) dans GTA VI sous VODKA 0.7.7, avec physique libsm64,
  rendu Direct3D 12 integre, audio Mario, armes 3D N64 et conduite de vehicules.

--------------------------------------------------------------------------------
  INSTALLATION EN 3 ETAPES (1-CLICK)
--------------------------------------------------------------------------------

  1. EXTRAIRE LE ZIP
     Faites clic droit sur "Vice64-0.9.0-VODKA.zip" -> "Extraire tout...".
     (Ne lancez pas l'installateur directement depuis l'interieur du ZIP.)

  2. LANCER L'INSTALLATEUR
     Double-cliquez sur "Install-Vice64.cmd".
     - L'installateur detecte automatiquement votre dossier VODKA 0.7.7.
     - Il cohabite proprement avec VISE 0.4.0 si vous l'avez deja installe.
     - Selectionnez votre copie legale de Super Mario 64 (version US).
       Astuce : vous pouvez aussi poser votre ROM (.z64, .v64 ou .n64) a cote
       de "Install-Vice64.cmd" avant de le lancer : elle est detectee,
       convertie en .z64 (auto-byteswap) et verifiee par SHA-256 automatiquement !

  3. JOUER !
     Lancez VODKA 0.7.7 normalement (Launcher ou CLI).
     Une fois en jeu, appuyez sur :
       - Clavier : F3
       - Manette : R3 + Fleche Gauche (D-Pad Left)
     Refaites le meme raccourci a tout moment pour revenir au personnage normal.

--------------------------------------------------------------------------------
  COMMANDES (DUALSENSE / XBOX / CLAVIER AZERTY & QWERTY)
--------------------------------------------------------------------------------

  Action                     | DualSense         | Xbox             | AZERTY (QWERTY*)
  ---------------------------+-------------------+------------------+-------------------
  Activer / Desactiver Mod   | R3 + Fleche G.    | RS + D-Pad Left  | F3
  Deplacement                | Stick gauche      | Left Stick       | Z Q S D (Z/Q/S/D*)
  Camera                     | Stick droit       | Right Stick      | Souris
  Sauter (Double/Triple)     | Croix (X)         | A                | Espace (Space)
  Coup de poing / Plongeon   | Carre             | X                | J
  Accroupi SM64 / Saut long  | R1                | RB               | Ctrl gauche
    / Charge au sol / BLJ    |                   |                  |
  Accroupi GTA VI (arme)     | Rond (O)          | B                | C
  Entrer / Sortir vehicule   | Triangle          | Y                | F
  Couverture murale          | Rond (O) / E      | B / E            | E
  Viser / Verrouillage PNJ   | L2                | LT               | Clic droit
  Recentrer la camera        | R3 (appui court)  | RS (tap)         | R
  Boost BLJ rapide           | L3                | LS               | B

  * Note clavier QWERTY : les touches SM64 lisent actuellement Z/Q/S/D (layout
    AZERTY) pour le deplacement, Espace (Saut), J (Action), Ctrl gauche (Z),
    F (Vehicule), C (Accroupi), E (Couverture), R (Camera) et F3 (Activation).
    La manette DualSense (USB & Bluetooth) et Xbox/XInput fonctionnent sans
    aucune configuration.

--------------------------------------------------------------------------------
  DUO MARIO + PRINCESSE PEACH (N64 1996)
--------------------------------------------------------------------------------

  Vice64 extrait automatiquement les modeles et textures d'origine de Mario ET
  de la Princesse Peach depuis votre ROM Super Mario 64 (US) locale :

    - char=auto (par defaut) :
        Jason = Mario 64  |  Lucia = Princesse Peach N64
    - duo=on (par defaut) :
        Lorsque Jason et Lucia sont ensemble (mode libre, missions, voitures,
        cinematiques), Mario ET Princesse Peach apparaissent en meme temps !
    - Vous pouvez aussi forcer "char=mario" ou "char=peach" dans tune.cfg.

--------------------------------------------------------------------------------
  REGLAGE EN DIRECT (tune.cfg)
--------------------------------------------------------------------------------

  Fichier : <VODKA>\plugins\Vice64\tune.cfg
  Reference : <VODKA>\plugins\Vice64\tune.cfg.default

  Les modifications dans "tune.cfg" sont rechargees automatiquement toutes les
  0.5 secondes sans redemarrer le jeu ! Lors d'une mise a jour de Vice64, votre
  "tune.cfg" personnel n'est jamais ecrase (seul "tune.cfg.default" est mis a
  jour).

  Principales options :
    char=auto       (auto | mario | peach)
    duo=on          (on | off : affichage simultane Mario + Peach)
    auto_start=off  (on pour activer des la 1ere frame en Nouvelle Partie/Intro)
    voice_cut=off   (off | ambient | all : voix Mario & sous-titres GTA VI)
    cam=centered    (centered | gta : camera centree & reculee)
    cam_dist=5.60   (distance camera)
    rig=auto        (auto | always | off : animations 15 parties & armes 3D)
    veh_ik=on       (on | off : placement des mains sur le volant en vehicule)

--------------------------------------------------------------------------------
  DEPANNAGE (TROUBLESHOOTING)
--------------------------------------------------------------------------------

  * "ROM invalide / SHA-256 different" :
    Seule la ROM Super Mario 64 version US (8 388 608 octets) est supportee.
    SHA-256 attendu apres conversion .z64 :
      17CE077343C6133F8C9F2D6D6D9A4AB62C8CD2AA57C40AEA1F490B4C8BB21D91
    Les versions EUR/PAL, JP, Shindou ou ROM hacks ne fonctionnent pas.

  * Le mod ne s'active pas en jeu quand j'appuie sur F3 :
    1. Verifiez que le bouton VISE dans le launcher VODKA 0.7.7 est bien ACTIVE
       (si xinput1_4.dll est renomme en .off/.disabled, mods\vise_bootstrap.dll
       se met volontairement en veille pour respecter votre choix VODKA).
    2. Verifiez que <VODKA>\plugins\Vice64\baserom.us.z64 est present.
    3. Consultez le journal : <VODKA>\plugins\Vice64\native.log et <VODKA>\vise.log.

  * Erreur de fichier verrouille pendant l'installation :
    Fermez completement vodka.exe puis relancez Install-Vice64.cmd.

  * Utilisation en ligne de commande (CLI) :
    Install-Vice64.cmd /install -VodkaDir "C:\Chemin\VODKA" -RomPath "C:\sm64.z64"
    Install-Vice64.cmd /uninstall -VodkaDir "C:\Chemin\VODKA"

--------------------------------------------------------------------------------
  DESINSTALLATION PROPRE
--------------------------------------------------------------------------------

  Fermez vodka.exe, puis double-cliquez sur "Uninstall-Vice64.cmd"
  (ou lancez "Install-Vice64.cmd /uninstall").

  - Supprime uniquement les fichiers installes par Vice64 (.vice64-install-manifest.json).
  - Vous demande si vous souhaitez conserver votre ROM "baserom.us.z64".
  - Conserve VISE intact si vous l'aviez deja ou si vous avez d'autres plugins .asi.
  - Ne touche jamais a vodka.exe ni a vos sauvegardes GTA VI.

================================================================================
  ENGLISH QUICK-START
================================================================================

  1. Right-click "Vice64-0.9.0-VODKA.zip" -> "Extract All...".
  2. Double-click "Install-Vice64.cmd".
     - Auto-detects VODKA 0.7.7 and safely coexists with VISE 0.4.0.
     - Pick your legal Super Mario 64 (US) ROM (.z64, .v64, or .n64 -- auto
       byteswapped to .z64 and SHA-256 verified).
  3. Launch VODKA 0.7.7 and press F3 (keyboard) or R3 + D-Pad Left (DualSense /
     Xbox controller) in-game to toggle Mario (Jason) & Princess Peach (Lucia).

  - Live config: <VODKA>\plugins\Vice64\tune.cfg (auto-reloads every 0.5s).
  - Uninstall: double-click "Uninstall-Vice64.cmd" (optionally keeps your ROM
    and preserves existing VISE / other .asi plugins).

  LEGAL NOTICE:
  No Nintendo ROM or copyrighted game assets are included in this archive.
  You must supply your own legally obtained Super Mario 64 (US) ROM.
  Third-party licenses (libsm64 CC0, VISE MIT) are included in the "licenses\"
  folder.
================================================================================
