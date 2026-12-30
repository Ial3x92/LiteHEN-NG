# Credits

LiteHEN is a derivative work, maintained by **Ial3x92**, built on the work of
many people in the PlayStation 5 homebrew community. It is Free Software under
the **GNU General Public License v3** (see `LICENSE`).

## Lineage

LiteHEN descends from a chain of GPLv3 projects:

```
John Törnblom — PS5 Payload SDK / Hijacker / ELF loader   (foundation)
        |
        v
etaHEN — LightningMods and contributors                   (source-code baseline)
        |
        v
onionHEN — aydencharles                                   (direct upstream;
        |                                                   forked from the
        v                                                   kvnhrt 0.0.12 build)
LiteHEN — Ial3x92                                          (this project)
```

## Authors and contributors

- **aydencharles** — author of **onionHEN**, the project LiteHEN is forked from.
- **LightningMods** — author of **etaHEN**, the source-code baseline inherited
  through onionHEN; original copyright holder on large parts of this codebase.
- **Kvnhrt** — the onionHEN 0.0.12 build this fork is based on.
- **John Törnblom** — PS5 Payload SDK, Hijacker and ELF loader that everything
  builds on (ps5-payload-dev).
- **ItsJokerZz** — nexHEN; the Hermes HBC semantic parser ported into this tree.
- **SiSTR0**, **EchoStretch**, **Specter** — PS5 scene research and tooling.
- **GoldHEN** — upstream lineage / reference.
- **Ben Hoyt** and **Vyacheslav Patkov** — the `inih` INI parser (third_party).
- **Steve Reid** — public-domain SHA-1 core used in libNidResolver.
- **phantomptr** (ps5upload) and **earthonion** (garlic-worker) — both GPL; the **Save manager** export/import workflow is LiteHEN's own idea, but the underlying **save-resign** (ownership re-pointing) is **adapted from** ps5upload's `save_owner.c`, cross-checked against garlic-worker and reworked to LiteHEN's own conventions.
- **AniketosHEN** — AlexZero and Andriushka.exe (GPLv3); ELF-loading and ptrace register-restore techniques adapted into LiteHEN's `liblitehen_elfldr`.
- **seregonwar** (PkgPathFinder, GPLv3) — FW 13.60 PKG-install ABI analysis (MetaInfo/PlayGoInfo, loaded-module lookup, retry order) used by LiteHEN's background PKG installer.
- **Plugins vs. SPRX loader** — the **plugin system** is inherited from **etaHEN** (LightningMods); the **SPRX `.sprx` loader** is inherited from **onionHEN** (aydencharles, `libonion_sprx`). LiteHEN's own contribution on top is the toolbox plugin management/integration and the game-close no-unload KP fix (`sprx_plugin_manager.cpp`, `prx_overlay.cpp`).
- **Toolbox XML (SceShellUI settings pages)** — imported from **etaHEN** (LightningMods) and re-adapted for LiteHEN, inherited here via onionHEN (`toolbox_xml.cpp`).
- **"Unload LiteHEN" button** — the stack-teardown mechanism (`BREW_SHUTDOWN_STACK` / `ShutdownStack`, daemon-side) is inherited from **onionHEN**; LiteHEN adds the Toolbox button that exposes it (`onpress_misc.cpp`, `toolbox_xml.cpp`).

Per-file copyright notices in the source headers are authoritative; this file
is a summary. If a credit is missing or wrong, please open an issue — correct
attribution matters and will be fixed.

## License

LiteHEN is licensed under the GPLv3. You may use, study, modify and
redistribute it under the terms of that license. See `LICENSE` for the full
text and `TRADEMARK.md` for notes on the LiteHEN name and logo.

The LiteHEN logo (`assets/logo.png`) is an original work by Ial3x92 (© 2026
Ial3x92, all rights reserved) and is not covered by the GPLv3.
