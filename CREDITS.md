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
- **phantomptr** (ps5upload) and **earthonion** (garlic-worker) — both GPL; LiteHEN's **Save manager** save-resign (export/import of saves, re-pointing ownership) is **adapted from** ps5upload's `save_owner.c` and cross-checked against garlic-worker, reworked to LiteHEN's own conventions.
- **AniketosHEN** (GPLv3) — ELF-loading and ptrace register-restore techniques adapted into LiteHEN's `liblitehen_elfldr`.
- **seregonwar** (PkgPathFinder, GPLv3) — FW 13.60 PKG-install ABI analysis (MetaInfo/PlayGoInfo, loaded-module lookup, retry order) used by LiteHEN's background PKG installer.

Per-file copyright notices in the source headers are authoritative; this file
is a summary. If a credit is missing or wrong, please open an issue — correct
attribution matters and will be fixed.

## License

LiteHEN is licensed under the GPLv3. You may use, study, modify and
redistribute it under the terms of that license. See `LICENSE` for the full
text and `TRADEMARK.md` for notes on the LiteHEN name and logo.
