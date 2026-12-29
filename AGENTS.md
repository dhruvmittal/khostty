# Agent Guidelines for Khostty

> [!CAUTION]
> ### STRICT DEVELOPER RESTRICTION: NO COMMITS OR PRS
> **Agents are strictly forbidden from running `git commit`, `git push`, or opening PRs (`gh pr create`).**
> All git commits, branch management, and PR submissions are reserved exclusively for the human developer. Confine work strictly to editing working files, building, testing, and reporting status.

---

## 1. Project Overview
- **Khostty**: Native KDE Plasma 6 terminal emulator powered by official `libghostty-vt` (C++20, Qt 6, Qt Quick, `QRhi`, KF 6).
- **Subsystems**:
  - `src/vt/` (`khostty_vt`): `libghostty-vt` wrapper, `PtyManager` (dedicated epoll I/O thread, `pidfd_open`), `TerminalSession`, `UrlScanner`.
  - `src/config/` (`khostty_config`): `KhosttyConfig` (`khosttyrc`), `ColorScheme` (Plasma / Breeze Dark / Catppuccin Mocha / Ghostty Default), `ActionRegistry`.
  - `src/model/` (`khostty_model`): `WorkspaceModel`, `WorklaneModel`, `SidebarModel`.
  - `src/font/` (`khostty_font`): per-window FreeType / HarfBuzz / Fontconfig `FontEngine`, `GlyphAtlas`, `SpriteRenderer`.
  - `src/render/` (`khostty_render`): `WindowRhiContext`, `TerminalRenderNode` (single-pass `QRhi`), `TerminalItem`.
  - `src/qml/` (`khostty_qml`): `AppController`, `AppMenuWatcher` (`com.canonical.AppMenu.Registrar`), `BlurHelper` (`KWindowEffects`), `TerminalPaneItem`, and Qt Quick / `org.kde.desktop` Breeze QML shell (`MainWindow.qml`, `WorklaneCanvas.qml`, `WorklaneSidebar.qml`, `PaneChrome.qml`, overlays/dialogs).

---

## 2. Build & Test Commands

The primary build environment is **Nix Flakes**.

```bash
# Enter dev shell (or prefix commands with `nix develop --command`)
nix develop

# Configure & build
cmake -B build -G Ninja
cmake --build build

# Clean rebuild
rm -rf build && cmake -B build -G Ninja && cmake --build build

# Run application & tests
./build/bin/khostty                             # Local build
nix run .#khostty                               # Via Nix directly
ctest --test-dir build --output-on-failure      # CTest suite
nix flake check                                 # Flake check
```

### Direct Package & Fallback Builds
- **Nix full package**: `nix build .#khostty` (binary at `./result/bin/khostty`).
- **Arch Linux**: `makepkg -si` (requires `libghostty-vt` + Qt6/KF6 deps).

---

## 3. Core Architectural Invariants
1. **Lock Order**: Inside `TerminalSession`, always acquire `m_terminalMutex -> m_renderStateMutex` (never reverse). Never emit Qt signals, touch `QClipboard`, or acquire `PtyManager` write-queue locks while holding `m_terminalMutex`.
2. **Session Ownership**: `WorklaneModel` owns every `std::shared_ptr<TerminalSession>`. QML `TerminalPaneItem` / `TerminalItem` hold only a binding reference and **never** create or destroy PTYs.
3. **Single Shortcut Owner**: `AppController` registers exactly one `QShortcut` (`Qt::WindowShortcut`) per unique sequence from `ActionRegistry`. Neither `Qt.labs.platform.MenuItem` nor `QQC2.MenuItem` binds `shortcut:` — shortcut text is display-only to prevent `Ambiguous shortcut overload` warnings. All action titles contain zero `&` mnemonics.
4. **ShortcutOverride**: `TerminalItem::event(QEvent::ShortcutOverride)` accepts every key event NOT explicitly claimed by `ActionRegistry::matchesKeyEvent` so Qt Quick / menus never steal `Tab`, `Alt+F`, `F10`, `Ctrl+C`, or `Escape`.
5. **Menu Bar & Blur**: In-window `QQC2.MenuBar` hides automatically when Plasma Global Menu (`com.canonical.AppMenu.Registrar`) is registered and defaults to visible (`showMenuBar == true`) otherwise. `BlurHelper` re-applies `KWindowEffects::enableBlurBehind()` on `PlatformSurface` / visibility changes.
6. **Terminal Environment**: `PtyManager` strips launcher vars and forces `TERM=xterm-256color` and `COLORTERM=truecolor` (no custom Ghostty terminfo or `GHOSTTY_RESOURCES_DIR` required).
7. **Viewport Occlusion**: `WorklaneCanvas` binds `TerminalPaneItem.occluded` from horizontal Flickable viewport bounds so offscreen panes perform 0 renders/sec.

---

## 4. StormDrain Memory Protocol
Persistent cross-session architectural invariants are managed via StormDrain MCP / CLI:
- **Inspect Invariants Before Edits**: Call `sd_recall(target_file="...")` or `stormdrain recall -t <path>`.
- **Primary Source Reader**: Call `sd_read(path="...")` or `stormdrain read <path>` for topological AST & invariants.
- **Record Discoveries**: Call `sd_memory(action="add", type="...", title="...", content="...")`.
- **Strict Storage Sandboxing**: Never directly inspect, query, or edit `~/.stormdrain` raw files; interact exclusively via `sd_*` tools or CLI.
