# LightTerm

A lightweight terminal for Linux with tabs, split panes, search, themes and a
settings dialog. The terminal emulation is written from scratch with only Xlib
and Xft – no GTK, no VTE, no scripting language. LightTerm runs as a single
process to keep memory use low.

There is also a separate Wayland build, `lightterm-wayland`, with the same
terminal core and features. It is built with `make wayland` and uses Wayland,
xkbcommon, Cairo and Pango instead of Xlib and Xft. See
[Wayland version](#wayland-version) below.

![Screenshot of LightTerm](docs/skarmbild.png)

Svensk dokumentation finns i [README.sv.md](README.sv.md).

## Features

- **Tabs** with a close button, new tab and tab switching.
- **Split panes** side by side or top/bottom, with keyboard focus navigation.
- **Scrollback** with bounded history (5000 lines by default), compressed when
  the terminal is idle.
- **Search** with next/previous match, case sensitivity and regular expressions.
- **Clickable links**: `Ctrl+click` opens a URL or file path. OSC 8 links are
  supported. `Ctrl+Shift+U` shows link hints – press the letter at the link to
  open it.
- **Shell integration** (OSC 7, OSC 133 and OSC 9;4): jump between prompts with
  `Alt+Page Up` / `Alt+Page Down`, copy the last command's output with
  `Ctrl+Shift+O`, inherit the directory for new tabs and show progress in the
  tab title.
- **Synchronized input** in split panes (`Ctrl+Shift+M`).
- **Tab activity**: a dot on tabs with new output and a bell indicator for
  background tabs.
- **Show or hide the window** with `lightterm --toggle` (X11 version).
- **Safe copy and paste**: paste with several lines asks for confirmation, and
  paste control characters are stripped. Clipboard writes from programs via
  OSC 52 are denied unless you enable `allow_osc52=true`.
- **Session restore**: window size, tabs, split layout and working directories
  are restored on the next start. Disable with `restore_session=false` or
  `--no-restore`.
- **Zoom** and fullscreen.
- **GNOME-like look**: a unified dark header in the terminal background color,
  centered title, new-tab, search and menu icons and round minimize, maximize and
  close buttons.
- **Twelve popular color themes**: Catppuccin Mocha, Catppuccin Latte, Nord,
  Dracula, Solarized Dark, Solarized Light, Gruvbox Dark, Tokyo Night,
  One Dark, Rosé Pine, Kanagawa and Monokai.
- **Settings** for theme, font, cursor shape, language, scrollback, shell and
  behavior.
- **Several windows** in one process.
- **Command-line flags** and a main menu with all commands.
- **Keyboard shortcut overview** (F1).
- **Terminal features**: UTF-8 and truecolor, bold and italic text, underline
  and strikethrough, alternate screen, scroll regions, bracketed paste, mouse
  reporting (1000/1002/1003/1006), focus reporting (1004), DEC special graphics
  (`ESC ( 0`), REP (`CSI b`), cursor style DECSCUSR (`CSI Ps SP q`), mode queries
  DECRQM (`CSI ? Ps $ p`), color queries (OSC 10/11), window titles via OSC and
  a font fallback for glyphs missing from the main font (for example emoji and
  symbols from scalable fonts).
- **English and Swedish UI**: English by default, Swedish when the locale starts
  with `sv` or `language=sv` is set in the settings.

## Dependencies

| Distribution | Build packages |
| --- | --- |
| Debian / Ubuntu | `sudo apt install build-essential pkg-config libx11-dev libxft-dev libfontconfig1-dev zlib1g-dev` |
| Fedora | `sudo dnf install gcc make pkgconf-pkg-config libX11-devel libXft-devel fontconfig-devel zlib-devel` |
| Arch Linux | `sudo pacman -S base-devel pkgconf libx11 libxft fontconfig zlib` |

At runtime the X11 libraries, Fontconfig and zlib are needed (`libx11-6`,
`libxft2`, `libfontconfig1` and `zlib1g` on Debian/Ubuntu). Xft pulls in
FreeType and Xrender.

## Build and install

```sh
make                  # builds build/lightterm
make deb              # builds dist/lightterm_1.2.0-1_amd64.deb (your architecture)
sudo make install     # installs to /usr/local
sudo make install PREFIX=/usr   # or directly into /usr
make uninstall        # removes what was installed
make clean            # removes build/ and dist/
make run              # builds and starts
```

`make install` installs:

- `$(PREFIX)/bin/lightterm`
- `$(PREFIX)/share/applications/se.lightterm.LightTerm.desktop`
- `$(PREFIX)/share/icons/hicolor/scalable/apps/lightterm.svg`
- `$(PREFIX)/share/man/man1/lightterm.1`
- `$(PREFIX)/share/lightterm/lightterm-integration.{bash,zsh,fish}`

For packaging you can set `DESTDIR`, for example
`make install DESTDIR=debian/lightterm PREFIX=/usr`.

`make install` installs the X11 version only and does not need the Wayland
development packages. The Wayland version is installed separately with
`make install-wayland` (see below).

## Wayland version

```sh
make wayland               # builds build/lightterm-wayland
make wl-harness            # builds the test compositor build/wl_harness
make smoke-wayland         # smoke tests for the Wayland binary
sudo make install-wayland  # installs binary, desktop entry, icon and man page
```

Wayland build packages:

| Distribution | Build packages |
| --- | --- |
| Debian / Ubuntu | `sudo apt install build-essential pkg-config libwayland-dev wayland-protocols libxkbcommon-dev libcairo2-dev libpango1.0-dev libfontconfig1-dev libx11-dev zlib1g-dev` |
| Fedora | `sudo dnf install gcc make pkgconf-pkg-config wayland-devel wayland-protocols-devel libxkbcommon-devel cairo-devel pango-devel fontconfig-devel libX11-devel zlib-devel` |
| Arch Linux | `sudo pacman -S base-devel pkgconf wayland wayland-protocols libxkbcommon cairo pango fontconfig libx11 zlib` |

At runtime it needs the Wayland client library, xkbcommon, Cairo and Pango
(`libwayland-client0`, `libxkbcommon0`, `libcairo2`, `libpangocairo-1.0-0` on
Debian/Ubuntu). The protocol stubs are generated at build time with
`wayland-scanner` from the installed `wayland-protocols`.

The Wayland binary uses the same terminal core, settings file and session file
as the X11 version: tabs, split panes, search, themes, preferences dialog,
session restore, shell integration, link hints and all keyboard shortcuts.
Drawing uses Cairo and Pango on `wl_shm` software buffers. Keyboard input uses
`wl_keyboard` with xkbcommon keymaps and key repeat from `wl_seat`; the pointer
uses `wl_pointer`. `make install-wayland` installs
`$(PREFIX)/bin/lightterm-wayland`,
`$(PREFIX)/share/applications/se.lightterm.LightTerm.wayland.desktop`,
the icon and `$(PREFIX)/share/man/man1/lightterm-wayland.1`.

Differences and limitations of the Wayland version:

- `-t` / `--toggle` cannot hide or show a window, because Wayland has no
  portable protocol for that. The flag is accepted and otherwise ignored; a
  normal window opens in the running instance. The help text does not list it.
- Only the regular clipboard (`CLIPBOARD` via `wl_data_device`) is implemented.
  Primary selection is not; middle-click pastes the regular clipboard.
- No input method (IME) support and no HiDPI or fractional scaling: buffers
  are rendered at scale 1 and the compositor may stretch them.
- Client-side decoration is requested with `xdg-decoration-unstable-v1` when
  the compositor advertises it; otherwise the compositor decides.
- One instance runs per Wayland display, using the Unix socket
  `$XDG_RUNTIME_DIR/lightterm-wayland-<display>.sock`. No D-Bus or portals.
- The Wayland build has been tested with a fake compositor (`make smoke-wayland`)
  and headless Weston, not yet on a full desktop compositor. Check it on your
  desktop before relying on it for daily use.

## Tests, sanitizers, fuzzing and benchmarks

```sh
make test             # unit tests for the terminal core, config and i18n
make asan             # builds build/lightterm-asan with ASan + LSan + UBSan
make smoke            # Xvfb smoke test: windows, shortcuts, session, LSan
make smoke-wayland    # Wayland smoke test with a fake compositor (no display)
make fuzz             # fuzzes the escape-sequence parser with sanitizers
make fuzz FUZZ_ITERS=20000
make security         # adversarial security tests + fuzzing (several seeds)
make security-wayland # Wayland security tests: OSC 52, links, session file
make bench            # memory and timing measurements under Xvfb
```

`make security` runs adversarial tests with ASan, LSan and UBSan for OSC 8
hyperlink floods, oversized and malformed OSC 52 requests, paste
sanitization, parser limits and hostile config files, then fuzzes the parser
with several seeds. `make security-wayland` checks that OSC 52 is blocked by
default, that links reach `xdg-open` as a single argument without a shell, and
that a deeply nested session file cannot crash the app.

The smoke test starts its own Xvfb on display `:77` and skips gracefully if
`Xvfb` or `xdotool` is not installed. On a local machine without system Xvfb,
you can point the scripts at another server with `LIGHTTERM_TEST_XVFB` and
`LIGHTTERM_TEST_XVFB_OPTS`. `make smoke-wayland` needs no display: it starts a
small built-in compositor (`tests/wl_harness.c`) and checks typing, splits,
tabs, search, overlays, menus, clipboard in both directions, paste
confirmation, resizing, selection copy, divider dragging and new windows.

GitHub Actions runs the same steps on every push and pull request
(`.github/workflows/ci.yml`).

## Debian package and releases

`make deb` builds a Debian package in `dist/`, for example
`lightterm_1.2.0-1_amd64.deb`. The package contains both programs
(`lightterm` and `lightterm-wayland`), their desktop files, the icon,
compressed man pages, shell integration scripts and documentation. Install it
with `sudo apt install ./dist/lightterm_1.2.0-1_amd64.deb`.

Prebuilt packages are published under
[Releases](https://github.com/felixarvid2/Lite-terminal/releases). A release is
created by `.github/workflows/release.yml` when a new or changed version file
in `docs/releases/v*.md` lands on `main`.

## Command-line flags

```
lightterm [OPTION…] [COMMAND [ARG…]]

  -d, --directory=DIR       Start in this directory
  -e, --execute             Run a command instead of the shell
  -t, --toggle              Show or hide the window in an already running LightTerm
      --no-restore          Do not restore the previous session
  -h, --help                Show help and exit
  -V, --version             Show version and exit
```

`lightterm-wayland` accepts the same options except `-t` / `--toggle`; run
`lightterm-wayland --help` for its help text.

After `-e` or `--`, the rest of the command line is treated as a command.
Examples:

```sh
lightterm
lightterm -d ~/Projects
lightterm -e htop
lightterm -e bash -c 'echo hello'
lightterm -- sh -c 'echo hello'
```

LightTerm runs as a single process. If it is already running, the command line
is sent to the existing process and a new window opens there. A new tab, pane
or window only starts a new terminal and a new shell – not a new program
process. The connection uses a Unix socket in `$XDG_RUNTIME_DIR` (otherwise
`/tmp`), so no D-Bus is needed.

## Keyboard shortcuts

| Action | Shortcut |
| --- | --- |
| New tab | `Ctrl+Shift+T` |
| New window | `Ctrl+Shift+N` |
| Close pane | `Ctrl+Shift+W` |
| Close tab | `Ctrl+Shift+X` |
| Close window | `Ctrl+Shift+Q` |
| Switch tab | `Ctrl+Page Up` / `Ctrl+Page Down` |
| Select tab 1–9 | `Alt+1` … `Alt+9` |
| Split right (side by side) | `Ctrl+Shift+R` |
| Split down (top/bottom) | `Ctrl+Shift+D` |
| Switch pane | `Ctrl+Shift+←` / `→` / `↑` / `↓` |
| Copy | `Ctrl+Shift+C` |
| Paste | `Ctrl+Shift+V` |
| Select all | `Ctrl+Shift+A` |
| Search | `Ctrl+Shift+F` |
| Next / previous match | `F3` / `Shift+F3` |
| Open link (hints) | `Ctrl+Shift+U` |
| Copy last command's output | `Ctrl+Shift+O` |
| Synchronize input in tab | `Ctrl+Shift+M` |
| Previous / next prompt | `Alt+Page Up` / `Alt+Page Down` |
| Clear scrollback | `Ctrl+Shift+K` |
| Zoom in / out | `Ctrl++` / `Ctrl+-` |
| Reset zoom | `Ctrl+0` |
| Fullscreen | `F11` |
| Settings | `Ctrl+,` |
| Keyboard shortcuts | `F1` |

In the search bar, the `Aa` and `.*` buttons toggle case sensitivity and regular
expressions. `Enter` goes to the next match and `Shift+Enter` to the previous
one. `Esc` closes the search bar. Right-click in the terminal opens the context
menu. Middle-click pastes the primary selection.

Pasting text that contains line breaks opens a confirmation dialog: `Enter`
pastes, `Esc` cancels. This protects a shell prompt from accidentally running
pasted commands.

## Links

Web addresses (`http://`, `https://`, `ftp://`, `www.`) and existing file paths
(`/path/file`, `~/file`, also with `:line` or `:line:column` at the end) become
clickable. Hold `Ctrl` and click a link to open it with `xdg-open`. Programs
that emit OSC 8 links (for example `ls --hyperlink`) work too.

`Ctrl+Shift+U` starts link hints: every visible link gets a letter. Press the
letter to open the link. `Esc` cancels. Disable clickable links with
`hyperlinks=false` in the settings.

## OSC 52 clipboard

Programs (for example tmux or a remote shell over SSH) can request a clipboard
write with OSC 52. LightTerm ignores these requests by default. Enable them with
`allow_osc52=true` in the settings or the `Allow OSC 52 (clipboard)` switch in
the preferences dialog. Requests are limited to the OSC buffer size (about 6 kB
of decoded text) and are applied to CLIPBOARD (`c`) or PRIMARY (`p`).

## Session restore

When the last window is closed, session restore saves the size of each window,
its tabs, the pane split tree (direction and ratio), the active pane and the
working directory of each pane to `$XDG_CONFIG_HOME/lightterm/session`
(`~/.config/lightterm/session` by default). On the next start without a command
argument, the layout is rebuilt and each pane starts your default shell in its
saved directory. Closing all windows removes the session file. Use
`--no-restore`, `-e`, `-d` or `restore_session=false` to skip restoring.

Running programs are not restored; only the layout and directories are.

## Shell integration

With shell integration LightTerm knows where each command prompt starts and
ends. This gives three things:

- `Alt+Page Up` and `Alt+Page Down` jump between command prompts.
- `Ctrl+Shift+O` copies the output of the most recently finished command.
- New tabs and panes inherit the directory of the shell (via OSC 7).

Programs can also show progress in the tab title with OSC 9;4. In bash and zsh
there is a helper `lightterm-progress 42` (0 turns it off).

Add the line for your shell (adjust the path if you installed to a prefix other
than `/usr/local`):

```sh
# ~/.bashrc
[ -n "$LIGHTTERM" ] && . /usr/local/share/lightterm/lightterm-integration.bash

# ~/.zshrc
[[ -n "$LIGHTTERM" ]] && source /usr/local/share/lightterm/lightterm-integration.zsh

# ~/.config/fish/config.fish
test -n "$LIGHTTERM"; and source /usr/local/share/lightterm/lightterm-integration.fish
```

Without the script the terminal works as usual, but prompt jumping and copying
command output are only available when the shell sends OSC 133.

## Settings

Change settings in the program with `Ctrl+,` or edit
`~/.config/lightterm/lightterm.ini` (or `$XDG_CONFIG_HOME/lightterm/lightterm.ini`).
The program writes the file when you save in the settings dialog and when a
window closes.

```ini
[appearance]
theme=dark
font=DejaVu Sans Mono
font_size=11
cursor_shape=block
cursor_blink=true
bold_is_bright=true

[behavior]
scrollback=5000
copy_on_select=true
audible_bell=false
hyperlinks=true
scroll_on_output=false
scroll_on_keystroke=true
shell=
allow_osc52=false
restore_session=true
language=auto

[window]
width=980
height=620
```

- `theme`: `dark` (Catppuccin Mocha), `light` (Catppuccin Latte), `nord`,
  `dracula`, `solarized-dark`, `solarized-light`, `gruvbox-dark`,
  `tokyo-night`, `one-dark`, `rose-pine`, `kanagawa`, `monokai`,
  `everforest-dark`, `ayu-mirage`, `palenight`, `cobalt2`, `zenburn`,
  `nightfox` or `github-dark`.
- `font` and `font_size`: font family and size.
- `cursor_shape`: `block`, `ibeam` or `underline`. A program can override the
  shape with DECSCUSR.
- `scrollback`: number of saved lines, 0–200000. Higher values use more memory.
- `copy_on_select`: copy automatically when text is selected (default: on).
- `audible_bell`: audible bell.
- `hyperlinks`: make links clickable with `Ctrl+click` and link hints.
- `scroll_on_output` and `scroll_on_keystroke`: when the terminal scrolls.
- `shell`: command that starts a new shell. Empty uses `$SHELL`.
- `allow_osc52`: allow programs to write the clipboard with OSC 52 (default:
  off).
- `restore_session`: restore tabs, panes and directories at start (default: on).
- `language`: `auto`, `en` or `sv`. `auto` chooses Swedish when `LC_ALL`,
  `LC_MESSAGES` or `LANG` starts with `sv`, otherwise English.
- `width` and `height`: default size for new windows.

Invalid values are corrected automatically to the nearest valid value. You can
edit the file by hand.

## Low memory use

LightTerm is built to use as little memory as possible:

- One process and one X11 window for all tabs, panes and windows.
- Only Xlib, Xft, Fontconfig and zlib are linked in – no GTK, VTE, GLib, Pango
  or Cairo.
- Own terminal emulation. Each cell uses 8 bytes (character, foreground,
  background, flags). Blank rows are allocated only when used.
- Scrollback is bounded to 5000 lines by default. Older lines are dropped. A
  history line stores only the cells actually used, not the full window width,
  so short lines shrink to a few dozen bytes. When the terminal has been idle
  for a while, full lines are compressed with zlib. Compact rows live in blocks
  that are returned to the operating system when empty, so memory drops again
  after scrollback is filled and cleared.
- Bold and italic fonts are loaded only when needed; fallback fonts are cached
  (up to 32) and released when fonts are reloaded or the window closes.
- The scrollback ring grows only when history fills and shrinks again when
  scrollback is cleared.
- The stripped binary is about 210 KB.

Measurements on 2026-12-28 (`make bench`, Xvfb 1280×800, DejaVu Sans Mono 11,
dark theme, default 980×620 window; figures include the shell process):

| Case | Peak RSS | PSS | Time |
| --- | --- | --- | --- |
| Start + empty terminal (`sh -c 'sleep 1'`) | 6.2 MB | – | 1.0 s |
| 1000 colored lines | 6.6 MB | – | 1.1 s |
| 5000 lines (full scrollback) | 8.1 MB | – | 1.1 s |
| 100 000 lines (peak RSS) | 8.7 MB | – | 1.6 s |
| 4 tabs after opening 3 more | 6.7 MB | 4.4 MB | – |
| 1 tab before opening more | 6.4 MB | 4.1 MB | – |

The times include the `sleep 1` in each test command. Most of the RSS is
shared, read-only libraries loaded into every dynamically linked X11 program.
Each extra tab costs roughly 100 kB RSS. Memory depends on the distribution,
fonts and how much scrollback is used. Each shell (for example bash) is a
separate process and is not counted separately.

## Known limitations

- Text is not reflowed when the window is resized or zoomed. Lines keep their
  columns, so content can be clipped at the right edge until you resize again.
- Fallback fonts cover scalable fonts with missing glyphs (monochrome Noto
  Emoji, Symbola, DejaVu Sans and similar). Color bitmap emoji fonts are not
  used by Xft. Emoji with VS16 selectors are rendered using the base character.
- The X11 program is developed and tested under Xvfb (X11 without a window
  manager), not on a real X11 desktop with a window manager. The Wayland
  version is tested with a fake compositor and headless Weston. Input methods
  (IME) and clipboard exchange with other programs are therefore only partly
  verified in both versions.
- Session restore rebuilds tabs, panes and directories, not running programs.
- Tabs cannot be reordered by dragging.
- OSC 52 clipboard writes are limited to about 6 kB per request.

## License

MIT. See [LICENSE](LICENSE).
