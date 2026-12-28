# docs/dev index

| File | Area | Original CLAUDE.md § |
|---|---|---|
| principles | rules for every change | 2–8, 10, 12, 33–36 |
| roadmap | release plan | 32 |
| build-deploy | build, deploy, target, SSH | 5, 29, 37.1–2 |
| platform | kernel, devices, storage, display, RGB, battery, power | 9, 22, 27, 28, 31, 37.4 |
| theming | theme engine target design (EPIC-008): layers, compile on install, web editor, sharing, nightly 4/5 split | — |
| ui | visuals, Settings, Slint, i18n, splash, GPU, themes, keyboard | 11–13, 37.3–4, 37.12, 37.21, 37.24 |
| home-users-oob | users, OOB, Home, library | 14–16, 37.10–11 |
| quick-menu-notify | Quick Menu, notifications | 17, 19, 37.7 |
| system | lifecycle, System settings, reset, wakeups, recovery, jobs, OTA | 20, 21, 37.6, 37.9, 37.16–17, 37.22–23 |
| audio | Product Audio | 23, 37.5 |
| connectivity | Wi-Fi, Bluetooth, remote, files, Syncthing | 24, 25, 37.19–20, 37.26 |
| input | controllers, mapping | 26 |
| emulation | RetroArch, game UX | 18, 37.13, 37.18 |
| gl-shim | desktop GL -> GLES shim for ports (MonoGame), bash-env.sh | — |
| external-apps | user-installed applications in Applications (manifest, sandbox, LAUNCH_APP) | — |
| ports-armhf | 32-bit ports: the downloadable armhf runtime (build, SourceForge, portsd, UI) | — |
| streaming-media | Moonlight, Steam Link, media, Web, screen casting | 37.14–15, 37.25, 37.27 |
| minimal-stack | prototype without labwc: UI on KMS, own small compositor, boot time, RAM | — |
| miniflip | Miyoo Mini Flip port (SSD202D): boot, flash, mainline, order of work | — |
| open-items | known defects | 37.8 |
| qa | test suite: levels nightly/rc/stable, safety rules, catalogue | — |
| perf-power | performance/battery roadmap (GPU, Mesa/Panfrost, clocks), status per step | — |
| mesa-263-perf-candidates | Mesa 26.3.x commit-by-commit performance candidate review for H700/G31 | — |

User-facing technical documentation (architecture, building, releasing, devices): `docs/technical/`. User guide: https://nuubos.github.io (since 2026-12-28), source in `../nuubos-site` (repo `nuubos/nuubos.github.io`, `docs/`); the GitHub wiki is no longer edited.
