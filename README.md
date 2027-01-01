<p align="center">
  <img src="assets/logo.png" alt="LiteHEN" height="128" width="128"/>
</p>

# LiteHEN

<p align="center">
  <a href="https://github.com/Ial3x92/LiteHEN-NG/releases/latest"><img src="https://img.shields.io/github/downloads/Ial3x92/LiteHEN-NG/total?label=downloads&color=brightgreen" alt="Total downloads"/></a>
  <a href="https://github.com/Ial3x92/LiteHEN-NG/releases/latest"><img src="https://img.shields.io/github/v/release/Ial3x92/LiteHEN-NG?label=latest&color=blue" alt="Latest release"/></a>
  <img src="https://img.shields.io/github/license/Ial3x92/LiteHEN-NG?color=orange" alt="License"/>
</p>

**LiteHEN** is a streamlined, lightweight modification of OnionHEN, designed for users who want a cleaner experience without unnecessary clutter.

This project is a derivative work based on `aydencharles/onionHEN` and is fully compliant with the **GNU General Public License v3**.

<p align="center">
  <img src="assets/screenshots/menu-en.png" width="45%" alt="LiteHEN main menu"/>
  <img src="assets/screenshots/pkg-payload-en.png" width="45%" alt="PKG & Payload menu"/>
  <br/>
  <img src="assets/screenshots/system-en.png" width="45%" alt="System & hardware settings"/>
  <img src="assets/screenshots/saves-en.png" width="45%" alt="Saves — export / import"/>
  <br/>
  <img src="assets/screenshots/saves-export-en.png" width="45%" alt="Export saves — game list"/>
  <img src="assets/screenshots/saves-export-confirm-en.png" width="45%" alt="Export save — confirmation"/>
  <br/>
  <img src="assets/screenshots/saves-export-done-en.png" width="45%" alt="Export save — done"/>
  <img src="assets/screenshots/saves-import-list-en.png" width="45%" alt="Import saves — USB archive list"/>
  <br/>
  <img src="assets/screenshots/saves-import-confirm-en.png" width="45%" alt="Import save — confirmation"/>
  <img src="assets/screenshots/saves-import-en.png" width="45%" alt="Import save — destination profile"/>
  <br/>
  <img src="assets/screenshots/cheats-en.png" width="45%" alt="Cheats menu"/>
  <img src="assets/screenshots/unload-en.png" width="45%" alt="Unload LiteHEN confirmation"/>
</p>

---

## 📦 Installation

LiteHEN ships as a PS5 ELF payload. **Supported firmware: up to 14.42.** On a compatible, already-exploited PS5, send `LiteHEN.elf` to your ELF payload loader (port `9021`). Grab the prebuilt ELF from the **Releases** page, or build it from source with the scripts in `scripts/`. You can also set LiteHEN to load automatically on boot with a payload auto-loader such as **Payload Manager**.

> **Loading note:** when launching via **Payload Manager**, loading can fail if you do anything else while it runs. Tap `LiteHEN.elf` and do nothing (for example, don't open Settings) until the process finishes. For a reliable launch, set it in Payload Manager's **Autoloader**.

---

## ✨ Functionality

LiteHEN injects a toolbox into the PS5 system UI (SceShellUI) that provides:

* **Cheats** — apply and manage in-game cheats, with sync of the community cheat collection; an in-game button combo opens the cheat menu (default Share; configurable: Off, R3+L3, L2+△, Long Options, Long Share, Share). LiteHEN's own per-game cheat-page controls let you update (re-download) or delete this game's cheat files.
* **PKG installer** — install packages directly from the toolbox.
* **User payload injection** — send ELF payloads from the toolbox (merged into the PKG menu).
* **SPRX plugin loader** — load `.sprx` plugins into the system.
* **Save manager** — export game saves to USB and import save zips back into a chosen profile, re-pointing ownership to the destination account.
* **Fan control** — set a custom fan temperature threshold (active by default at 74 °C, editable).
* **In-game overlay** — on-screen CPU/GPU temperatures (on by default, top-left), with optional FPS and fan speed; position configurable.
* **License activation** — activate the offline video-codec licenses for disc movies (MPEG-2, VC-1, HEVC, HEVC software decoder).
* **Offline account activation** — unlock local PSN account activation.
* **Show Title ID** — display each game's Title ID (on by default).
* **Remote Play** — remote play configuration.
* **UI language** — System, English, Français, Deutsch, Italiano, Español.
* **NP environment** — switch the PlayStation Network environment (e.g. `np`, `sp-int`).
* **Rest Mode resilience** — the daemon re-injects the toolbox and re-binds its listeners automatically after the console wakes from standby.

Many of these are inherited from OnionHEN; see `CREDITS.md` for attribution.

---

## 📂 File paths (examples)

**Cheats** (supported formats: `mc4`, `json`, `shn`, `shnext`)
`LiteHEN/cheats/PPSA01234_01.001.001.json`

**XML / patch**
`LiteHEN/cheats/PPSA01234_01.001.001.xml`

When there is more than one cheat or XML file for the same game and version, append `_00000000` to the name, before the extension:
`PPSA01234_01.001.001_00000000.json`
`PPSA01234_01.001.001_00000000.xml`

**Payloads**
`LiteHEN/payloads/name.elf`

**Plugins**
`LiteHEN/plugins/name.plugin`

**PRX / SPRX modules**
`LiteHEN/sprx/name.prx`
`LiteHEN/sprx/name.sprx`

> ⚠️ PRX/SPRX modules must be compatible with the running game, otherwise they will cause a Kernel Panic (KP).

---

## 💾 Saves — export / import

**Export saves to USB**

> ⚠️ Requirement: use an **exFAT**-formatted USB drive and plug it into a PS5 port before you start.

1. Open LiteHEN on the PS5 and go to **Saves → Export**.
2. Select the game to export.
3. Wait for it to finish: an archive is created in the **root** of the drive — `PPSA12345.zip`.

**Import saves from USB**

> ⚠️ Important: before importing, launch the game on the PS5 at least once and create a save.

1. Put the save `.zip` in the root of the USB drive — `PPSA12345.zip`.
2. Plug the USB into the PS5, open LiteHEN and go to **Saves → Import**.
3. Select the game's code and confirm which account to import it to.
4. On success it shows "Imported".

---

## 🚀 Features & Optimizations (LiteHEN Edition)

Compared to the standard build (OnionHEN), the LiteHEN edition has been completely re-engineered for maximum stability, fast performance, and a drastically reduced memory footprint on the PS5.

### 🧠 System & Performance Optimizations
* **Reduced compiler overhead:** Most C++ modules (`liblitehen_detour`, `liblitehen_proc`, `liblitehen_sprx`, `liblitehen_ipc`, `liblitehen_settings`, `liblitehen_fps`, `libhijacker`) build with `-fno-exceptions`, skipping C++ exception-handling tables.
* **Per-module optimization levels:** There's no single blanket flag across the whole payload; hot-path modules (`libhijacker`, `liblitehen_elfldr`, `libNidResolver`, `libNineS`) build at `-O3`, most others at `-O2`.
* **Stripped binaries:** Every shipped target runs a post-build `objcopy` pass (`litehen_strip_debug` in `source/cmake/LiteTarget.cmake`) that removes DWARF debug sections and unneeded symbols, while the unstripped objects stay in the build tree for symbolication.
* **Anti-Kernel Panic hardening:** Game close (Home/Quick Menu) does an atomic process kill with no SPRX unload step first -- unloading before killing a still-running process risks unmapping a module's code out from under a thread still executing inside it, which was a real, intermittent KP cause; a bare kill tears down the whole address space at once instead. Separately, the ptrace-based remote-call path (`pt_call`/`pt_syscall` in `liblitehen_elfldr/source/pt.c`) now enforces a wall-clock timeout on its single-step loop so a stuck target process can no longer hang it indefinitely.

### 🎨 Clean & Responsive User Interface (UI)
The structure of `toolbox_xml.cpp` has been streamlined to make the settings menus instantaneous and highly responsive:
* **Merged PKG & Payloads:** Completely removed the standalone payload group. User payload injection is now seamlessly integrated into the primary PKG menu for a faster and cleaner navigation experience.
* **Direct Fan Control:** Removed the redundant master switch toggle. The numeric threshold input field is now fully active and immediately accessible right when you enter the system settings.
* **Stripped Visual Clutter:** Removed unnecessary background art, graphical icons, and secondary descriptions (`std::nullopt`) across main groups to drastically reduce UI rendering overhead.

---

## 🛠️ Credits & Acknowledgments

LiteHEN exists because of the PS5 homebrew and reverse-engineering community.

### Authors
* Ial3x92 — LiteHEN author and maintainer

### Testers
* Nino19
* Piscariello
* Redfox
* Skynet
* Fra90Leon

### Based on
* **onionHEN** — aydencharles; the project LiteHEN is forked from (kvnhrt's onionHEN 0.0.12 build)
* **etaHEN** — LightningMods and contributors; source base of this tree
* **GoldHEN** — SiSTR0 and contributors; the PS4 all-in-one HEN this project takes after

### Referenced
* **kstuff-lite** — EchoStretch, sleirsgoevy, Drakmor and contributors; Rest Mode Toolbox recovery follows its SceSysCore NOTE_EXEC watch for NPXS40087 and wait for libSceNpTrophy.sprx / libSceNpTrophy2.sprx
* **ps5-payload-manager** — itsplk; listen-socket rebind after Rest Mode (Unix IPC and TCP accept-fail self-heal) follows this project
* **RunPayload** — Sharks (SHARKSIT); web-based PS5 ELF payload bundler that embeds several ELFs into one launcher sent to the `9021` loader, used to integrate payloads into LiteHEN
* **HEN-Cheats-Collection** — TeeKay87; the community cheat collection downloaded by the built-in cheat sync
* **PHU Games Tools** — ArkSama; the in-game FPS counter follows PHU Games Tools skip-hook sampling (/dev/dce scanout and DMAP reads of libSceAgcDriver)
* **nexHEN** — ItsJokerZz; the inject / Rest-Mode **settle gate** (shell-stability wait before injection) follows nexHEN's settle (`shell_settled()` / `entry_settle`); game-close behavior (`KillAppWithReason_Hook` in `prx_overlay.cpp`) was checked against nexHEN's `app_exit()`, which also does a bare kill with no SPRX unload step first; LiteHEN also imported its Hermes HBC semantic parser (`shellui/hbc/`, see Used or embedded below)
* **ps5upload** — phantomptr (GPL-3.0-or-later); the Save manager export/import feature is LiteHEN's own idea, but its **save-resign** (ownership re-pointing) is **adapted from** ps5upload's `save_owner.c`
* **garlic-worker** — earthonion (`git.etawen.dev/earthonion/garlic-worker`, GPL); runs the same save-ownership mechanism in production, cross-checked for LiteHEN's Save manager
* **AniketosHEN** — AlexZero and Andriushka.exe (GPLv3); LiteHEN's ELF loader and ptrace path (`liblitehen_elfldr`: `elfldr.c`, `pt.c` register-restore) adapt techniques from it
* **PkgPathFinder** — seregonwar (GPLv3); its FW 13.60 static analysis (PKG MetaInfo/PlayGoInfo ABI, loaded-module lookup, shellui-path-first retry) informs LiteHEN's background PKG installer
* **Plugin system & SPRX loader** — the **plugin system** is inherited from **etaHEN** (LightningMods); the **SPRX `.sprx` loader** is inherited from **onionHEN** (aydencharles, `libonion_sprx`). LiteHEN's own work on top is the toolbox plugin management/integration and the game-close no-unload KP fix (`sprx_plugin_manager.cpp`, `prx_overlay.cpp`)

### Used or embedded
* **PS5 Payload SDK** — John Törnblom; Prospero toolchain and headers, and the vendored `pt.c`/`elfldr.c` ptrace/ELF-loading code this project builds its SPRX loader and injection on
* **elfldr** — John Törnblom; first-hop loader on port 9021; not shipped in the payload
* **libNidResolver** — part of the OnionHEN codebase this project derives from (upstream classifies it as its own, not third-party); resolves kernel/libkernel function names such as `sceKernelStopUnloadModule` by NID (symbol ID); SHA-1 core by Steve Reid (public domain), GPLv2, see `source/libNidResolver/LICENSE`
* **kstuff-lite** — EchoStretch, sleirsgoevy, Drakmor, and contributors; optional kstuff.elf
* **Hermes HBC semantic parser** (`hermes_image.cpp`/`.hpp`) — originally etaHEN/LightningMods, ported via nexHEN's `shellui/hbc/` by ItsJokerZz; parses and patches the HomeUI's Hermes bytecode bundle
* **libhijacker** — astrelsky; process hijack and kernel R/W
* **NineS** — buzzer-re; ShellUI injection
* **Keystone Engine** — Nguyen Anh Quynh; assembler used for ShnExt assembly support
* **cJSON** — Dave Gamble and cJSON contributors; JSON parsing
* **7-Zip LZMA SDK** — unpacker decompression
* **miniz** — Rich Geldreich; cheat-file decompression
* **SHA-256 (cheat_support)** — Brad Conte; hashing used by the cheat-file parser
* **SHA-1** — Steve Reid (public domain); used by libNidResolver and by `third_party/sha1/sha1.hpp` in libhijacker's NID resolution and shellui

---

## ⚖️ License & Disclaimer

This project is licensed under the **GNU General Public License v3.0**. Third-party components retain their respective licenses and notices.

The **LiteHEN name and logo** are not covered by the GPL and may not be used to brand modified or forked versions as official — see `TRADEMARK.md`. Full attribution and project lineage are in `CREDITS.md`.

LiteHEN is an unofficial homebrew project and is not affiliated with Sony Interactive Entertainment. Use it only on hardware you own and at your own risk. No warranty is provided.
