# Khostty

I like [Ghostty](https://ghostty.org/) and I like KDE Plasma. Unfortunately for me, Ghostty uses GTK for its UI elements on Linux. While this is a reasonable choice, my preference is to have something that feels more consistent on my desktop. Now that `libghostty-vt` exists, it's possible to have my cake and eat it too.

My goals are as follows:

- Bring many of the things I like about Ghostty to my KDE desktop in a native-feeling way
- Render natively via Qt Quick + `QRhi` with per-window FreeType / HarfBuzz glyph atlases
- Create a tool that scales across all my use cases, from the basic every-day terminal to the serious developer environment
- Explore some fun concepts for terminal UI/UX, such as sidescrolling panes (Worklanes) and future SSH session domains
- Stay maintainable by consuming official `libghostty-vt` as a normal dependency — no Zig fork or patched Ghostty bridge

<details>
<summary><b>Prior Art</b></summary>

- Ghostty, `libghostty-vt`
- [Qhostty](https://github.com/angristan/qhostty), a Qt fork of Ghostty
- [Zentty](https://zentty.org/), which inspired the [niri-wm](https://github.com/niri-wm/niri) style worklanes

</details>

---

## Quickstart & Installation

### Run Directly via Nix

```bash
# Run immediately without installing
nix run github:dhruvmittal/khostty
```

<details>
<summary><b>NixOS Flake Configuration</b></summary>

Add Khostty to your system flake inputs:

```nix
{
  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
    khostty = {
      url = "github:dhruvmittal/khostty";
      inputs.nixpkgs.follows = "nixpkgs";
    };
  };

  outputs = { self, nixpkgs, khostty, ... }: {
    nixosConfigurations.myhostname = nixpkgs.lib.nixosSystem {
      system = "x86_64-linux";
      modules = [
        ({ pkgs, ... }: {
          environment.systemPackages = [
            khostty.packages.${pkgs.system}.default
          ];
        })
      ];
    };
  };
}
```

</details>

<details>
<summary><b>Local Development Build</b></summary>

Enter the dev shell and compile using CMake and Ninja (no Zig toolchain required):

```bash
# Enter the build shell with Qt6, KF6, Fontconfig, FreeType, HarfBuzz, and libghostty-vt
nix develop

# Configure, build, and test
cmake -B build -G Ninja
cmake --build build
ctest --test-dir build --output-on-failure

# Launch local binary
./build/bin/khostty
```

</details>

### Install on Arch Linux

```bash
# Requires libghostty-vt + Qt6/KF6 packages (see PKGBUILD)
makepkg -si
```

---

## Keybindings

Khostty aligns with both Ghostty and native KDE shortcuts. All actions use a single shortcut owner (with zero `&` mnemonics) so terminal apps keep full access to `Tab`, `Alt+F/B/D`, `F10`, `Ctrl+C`, and `Escape`:

| Action | Shortcut | Context |
| :--- | :--- | :--- |
| **New Tab** | <kbd>Ctrl</kbd> + <kbd>Shift</kbd> + <kbd>T</kbd> | Tabs |
| **New Window** | <kbd>Ctrl</kbd> + <kbd>Shift</kbd> + <kbd>N</kbd> | Windows |
| **Close Active Terminal** | <kbd>Ctrl</kbd> + <kbd>Shift</kbd> + <kbd>W</kbd> | Tabs / Splits |
| **Close Tab** | <kbd>Ctrl</kbd> + <kbd>Shift</kbd> + <kbd>Alt</kbd> + <kbd>W</kbd> | Tabs |
| **Next / Previous Tab** | <kbd>Ctrl</kbd> + <kbd>Shift</kbd> + <kbd>Right</kbd> / <kbd>Left</kbd> (or <kbd>Ctrl</kbd> + <kbd>PgDn</kbd> / <kbd>PgUp</kbd>) | Tabs |
| **Go to Tab 1–9** | <kbd>Alt</kbd> + <kbd>1</kbd> .. <kbd>9</kbd> (active when 2+ tabs exist) | Tabs |
| **Split Right** (New Column) | <kbd>Ctrl</kbd> + <kbd>Shift</kbd> + <kbd>O</kbd> | Worklanes |
| **Split Down** | <kbd>Ctrl</kbd> + <kbd>Shift</kbd> + <kbd>E</kbd> | Worklanes |
| **Toggle Split Zoom** | <kbd>Ctrl</kbd> + <kbd>Shift</kbd> + <kbd>Return</kbd> | Worklanes |
| **Equalize Splits** | <kbd>Ctrl</kbd> + <kbd>Alt</kbd> + <kbd>=</kbd> | Worklanes |
| **Navigate Splits** | <kbd>Ctrl</kbd> + <kbd>Alt</kbd> + <kbd>Arrow Keys</kbd> | Worklanes |
| **Toggle Worklane Sidebar** | <kbd>Ctrl</kbd> + <kbd>Shift</kbd> + <kbd>B</kbd> | View |
| **Command Palette** | <kbd>Ctrl</kbd> + <kbd>Shift</kbd> + <kbd>P</kbd> | View |
| **Find in Buffer** | <kbd>Ctrl</kbd> + <kbd>Shift</kbd> + <kbd>F</kbd> | Search |
| **Clear Scrollback** | <kbd>Ctrl</kbd> + <kbd>Shift</kbd> + <kbd>K</kbd> | View |
| **Copy / Paste** | <kbd>Ctrl</kbd> + <kbd>Shift</kbd> + <kbd>C</kbd> / <kbd>Ctrl</kbd> + <kbd>Shift</kbd> + <kbd>V</kbd> | Clipboard |
| **Zoom In / Out / Reset** | <kbd>Ctrl</kbd> + <kbd>+</kbd> / <kbd>-</kbd> / <kbd>0</kbd> | View |
| **Toggle Menu Bar** | <kbd>Ctrl</kbd> + <kbd>Shift</kbd> + <kbd>M</kbd> | Settings |
| **Preferences** | <kbd>Ctrl</kbd> + <kbd>,</kbd> | Settings |

<details>
<summary><b>Worklanes & Sidebar Overview</b></summary>

* **Worklanes**: Tabs are horizontal canvases of columns and vertical splits powered by a GPU `Flickable`. Offscreen columns are occluded automatically (0 renders/sec).
* **Collapsible Sidebar**: Inspect tabs, panes, working directories, and alert badges. Drag cards with internal pointer drag to reorder or move panes across tabs; hold <kbd>Ctrl</kbd> while dragging to stack under instead of inserting a new column.
* **Plasma Global Menu**: Exports menus via `Qt.labs.platform.MenuBar` and hides the in-window menu bar automatically when `com.canonical.AppMenu.Registrar` is active.

</details>

---

## Configuration

All Khostty settings are stored natively in `~/.config/khosttyrc` (managed via the Preferences dialog — no `~/.config/ghostty/config` or Konsole profiles required):

* **Color Schemes**: `Plasma` (follows KDE Plasma colors automatically), `Breeze Dark`, `Catppuccin Mocha`, and `Ghostty Default`, with optional per-color overrides and custom accent color.
* **Window Translucency & Blur**: Opacity slider paired with KDE Wayland blur-behind (`KWindowEffects`).
* **Fonts**: Follows KDE system fixed font by default, or configure a custom family/size.
* **Behavior & Security**: Working directory inheritance for new tabs/splits, pane header visibility, horizontal scrollbar toggle, menu bar visibility, unsafe paste confirmation, and OSC 52 clipboard read prompting.

## AI Disclosure

I am using AI tools including Google's Antigravity IDE during development. I am using agentic AI to debug and refactor.

## Contributing

- Please feel free to fork or PR me
- This is a hobby project, so I'm more likely to respond to issues that also come with solutions
- AI code ok but please write your own issues and PRs, I will probably stop reading if it looks or feels like there's nobody on the other end
