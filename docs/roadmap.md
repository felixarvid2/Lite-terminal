# LightTerm roadmap to 3.0.0

Status: 3.0.0 is released. All releases through 3.0.0 are done; see
`docs/releases/` for the release notes. The stretch goal (SSH attach) is
not included.

This roadmap describes the planned releases from 1.2.0 to 3.0.0. Versions
follow semantic versioning: the 1.x line adds features without breaking
settings or command-line use, while 2.0.0 and 3.0.0 are major releases
because they change the architecture or the config format.

There are no calendar dates. A release is published when its scope is done
and its exit criteria are met. Scope can move to a later release; quality
and low memory use come before speed of delivery.

## Where we want to be at 3.0.0

- A terminal that is ready for daily work on both X11 and Wayland, on GNOME,
  KDE Plasma and Sway, with working input methods, HiDPI scaling, clipboard
  and drag-and-drop.
- Still light: low memory use, fast start, no GTK, VTE or GLib, and a small
  dependency set.
- Complete: reflow on resize, drag to reorder tabs, inline images, modern
  keyboard protocols, color emoji and configurable key bindings.
- A persistent session: closing a window does not kill the shells, and you
  can attach a new window to the same session later.

## Principles for every release

- **Stay small and fast.** Keep the benchmark table in the release notes.
  Idle CPU stays near zero. Memory and start time stay within the budget.
- **Same features on X11 and Wayland.** Differences are allowed only where
  a protocol makes a feature impossible, and they are listed in the README.
- **Safe defaults.** OSC 52 stays off by default, multi-line paste asks for
  confirmation, and links never go through a shell.
- **Tested.** `make test`, `make asan`, `make smoke`, `make smoke-wayland`,
  `make security`, `make security-wayland` and `make fuzz` pass, and CI is
  green.
- **Documented.** Each release updates the English and Swedish README, the
  man pages, and adds `docs/releases/vX.Y.Z.md`. `make deb` builds a package
  from the same source.
- **No new mandatory dependency** unless it replaces hand-written code and
  keeps memory use low.

## Overview

| Version | Theme | Main changes |
| --- | --- | --- |
| 1.3.0 | Daily-driver polish | Reflow, tab reorder, synchronized output, real-desktop test pass |
| 1.4.0 | Wayland parity | Input methods, HiDPI and fractional scaling, primary selection, file drop |
| 1.5.0 | Speed and rendering | Damage tracking, keyboard protocols, color emoji, larger OSC 52 |
| 1.6.0 | Selection, search and links | Block selection, match count, editor links with line numbers |
| 1.7.0 | Tabs, panes and windows | Scrollable tab bar, rename tabs, close confirmation, pane control |
| 1.8.0 | Preferences and notifications | All settings in the dialog, desktop notifications, visual bell |
| 1.9.0 | Preparation for 2.0 | Bug fixes, deprecation warnings, design choice for one entry point |
| 2.0.0 | One program, config v2 | Runtime X11/Wayland selection, versioned config with migration |
| 2.1.0 | Inline images | Sixel and Kitty graphics protocol |
| 2.2.0 | Your LightTerm | Custom themes from files, configurable keys, live reload, profiles |
| 2.3.0 | Appearance | Window opacity, window padding, theme preview |
| 2.4.0 | Terminal compatibility | Terminfo entry, underline styles, OSC 4 and DECRQSS |
| 2.5.0 | Shell integration | Setup helper, more shells, richer prompt marks |
| 2.6.0 | Keyboard access and scale | Keyboard-only dialogs, focus ring, UI scale |
| 2.7.0 | Fast under load | Responsive input under heavy output, cheaper scrollback, stress benchmarks |
| 2.8.0 | Session server preview | Experimental session server behind a flag |
| 2.9.0 | Preparation for 3.0 | Stabilize the session server, finish migrations, no new features |
| 3.0.0 | Persistent sessions | Session server, detach and attach, shells survive window close |

## 1.3.0 – Daily-driver polish

Goal: remove the small problems that show up in daily use.

- **Reflow on resize and zoom.** Lines wrap again to the new width, and
  selection, search matches and link hints stay on the right text. Scrollback
  rows need to remember whether they wrapped and their original width; this
  changes the stored row format, so measure the memory cost.
- **Drag to reorder tabs** in the header bar, on X11 and Wayland.
- **Synchronized output** (DEC mode 2026) to reduce flicker in full-screen
  programs.
- **Real-desktop test pass.** Check GNOME (X11 and Wayland), KDE Plasma and
  Sway. Record the tested versions and findings in the release notes, and
  fix what fails.

Exit criteria: reflow has unit tests and smoke tests; the tested desktop
combinations are listed in the release notes; all standard checks pass.

## 1.4.0 – Wayland parity

Goal: the Wayland build is as capable as the X11 build on modern desktops.

- **Input methods.** Support `text-input-v3` on Wayland. Keep XIM on X11
  and verify both with a real input method such as ibus or fcitx.
- **HiDPI and fractional scaling.** Render at the real scale with
  `wp_viewporter` and `wp_fractional_scale_v1` so text stays sharp at 125%,
  150% and 200%.
- **Primary selection.** Support `wp_primary_selection_unstable_v1` on
  Wayland, so middle-click pastes the selected text as on X11.
- **Drag and drop of files.** Dropping files on a window inserts their
  paths, shell-quoted, with the same confirmation as a multi-line paste.

Exit criteria: the fake compositor in the test harness simulates scale and
primary selection; the README list of Wayland differences shrinks to real
protocol limits such as `--toggle`; the desktop test pass includes these
features.

## 1.5.0 – Speed and rendering

Goal: lower latency and polish the text rendering.

- **Damage tracking on Wayland.** Repaint only changed regions instead of
  the whole buffer. Keep a full-repaint fallback for complex cases.
- **Keyboard protocols.** Kitty keyboard protocol and xterm
  `modifyOtherKeys`, with a plain fallback for programs that do not ask
  for them.
- **Color emoji.** Image-based fallback for color emoji, including VS16
  handling, when the main and fallback fonts do not provide a glyph.
- **Larger OSC 52 requests.** Allow clipboard writes above the current
  6 kB limit by accepting a stream of requests, with a configurable cap.
  OSC 52 stays off by default.
- **Measurements.** Extend the benchmark script to cover the Wayland build,
  idle CPU and key-to-paint latency, and record the numbers in the release
  notes.

Exit criteria: new tests cover keyboard protocol modes and OSC 52 limits;
sanitizers and fuzzing stay clean; memory stays within the budget.

## 1.6.0 – Selection, search and links

Goal: make text selection, search and links work the way people expect.

- **Block selection.** Hold `Alt` and drag to select a rectangle. Copy takes
  only the selected columns from each line, padded with spaces where a line
  is shorter.
- **Search count.** The search bar shows the current match and the total,
  for example `3 of 17`. `Esc` restores the scroll position from before
  the search.
- **Editor links.** File links with `:line` or `:line:column` open in
  `$VISUAL`, then `$EDITOR`, then an `editor=` setting, at the right line and
  column. Plain paths and URLs still use `xdg-open`. The editor is started
  directly, never through a shell.

Exit criteria: unit tests cover block extraction (short lines, wide
characters, empty selection) and match counting; smoke tests check the search
count and that editor links get the line and column as separate arguments.

## 1.7.0 – Tabs, panes and windows

Goal: keep the layout usable with many tabs and panes.

- **Tab overflow.** Tabs shrink to a readable minimum width, then the tab
  bar scrolls with the mouse wheel and the tab shortcuts. The active tab is
  always visible.
- **Rename a tab.** Double-click a tab or use the menu to give it a name.
  The name stays until the tab closes, session restore keeps it, and
  clearing it returns to the automatic title.
- **Close confirmation.** Closing a tab or window while a child process is
  still running asks first. A shell at its prompt closes without a question.
- **Pane control.** Resize the active pane with the keyboard, maximize and
  restore the active pane, and make all panes equal. Divider ratios stay
  saved and restored.

Exit criteria: the smoke tests cover rename, close confirmation and pane
resize on both backends; the tab layout has unit tests for 1, 5 and 20 tabs.

## 1.8.0 – Preferences and notifications

Goal: most people never need to edit the config file by hand.

- **Complete preferences dialog.** Every key in `lightterm.ini` has a
  control in the dialog, grouped like the file, with the same validation.
  Add a Reset to defaults button.
- **Desktop notifications.** Programs can send notifications with OSC 9 and
  OSC 777. LightTerm forwards them to the desktop notification service when
  the window is not focused (`notifications=true`, default off) and keeps
  the tab marker otherwise. With no notification service, it falls back
  without an error.
- **Visual bell.** A short flash of the header or frame as an alternative
  to the audible bell, and an urgency hint on X11 for bells in background
  tabs.

Exit criteria: a test confirms that every config key has a dialog control;
notifications run against a test double for the notification service; all
standard checks pass and memory stays within the budget.

## 1.9.0 – Preparation for 2.0

Goal: leave 1.x in good shape and make 2.0 a small step.

- **No new features.** Fix bugs from the real-desktop test pass and user
  reports, and add a regression test for each fix.
- **Deprecation warnings.** Keys and behaviors that config v2 changes or
  removes print one warning line at startup with the replacement. Old files
  keep working.
- **Decide the 2.0 entry point.** Measure one binary with both backends
  against a small launcher plus two backend binaries: package size, memory,
  start time and dependencies. Record the decision and the reasons in a
  design note.
- **Migration dry run.** Write and test the v1 to v2 config migration
  against sample files with invalid values, comments and missing sections.

Exit criteria: the migration handles all sample files; the design note is
recorded; there are no open critical bugs; all checks and CI are green.

## 2.0.0 – One program, config v2 (breaking)

Goal: remove the split between the two builds and give settings room to
grow.

- **One entry point.** `lightterm` selects Wayland when a Wayland display is
  available and X11 otherwise. A flag such as `--backend=x11|wayland`
  overrides the choice. The design review at the start of this release
  decides between one binary with both backends and a small launcher that
  starts the right backend, so installations do not gain unused libraries.
- **Config v2.** A versioned `lightterm.ini` with a version key, automatic
  migration of v1 files (with a backup copy), and validation that reports
  the line number of a bad value. New sections hold key bindings and custom
  themes.
- **Breaking changes:** the config format version and the installed entry
  points (`lightterm-wayland` becomes an alias). Migration is automatic and
  documented in the release notes.

Exit criteria: a v1 config with valid, invalid and missing values migrates
correctly in tests; X11 and Wayland builds are tested from the same source
tree; the README documents the new config and the migration.

## 2.1.0 – Inline images

Goal: show images inside the terminal without heavy dependencies.

- **Sixel graphics** and the **Kitty graphics protocol**, drawn in the
  shared terminal core and both renderers.
- Images stay with their text when scrolling, are removed with the
  scrollback, and have a per-image and a total memory limit. The oldest
  image in scrollback is dropped first.
- Hostile or oversized image data is handled like malformed escape
  sequences: bounded memory, no crash, no leak.

Exit criteria: unit tests decode Sixel and Kitty test images, security
tests send oversized and malformed images, fuzzing includes both parsers,
and memory stays within its limit under `make bench`.

## 2.2.0 – Your LightTerm

Goal: make LightTerm easy to shape without editing source code.

- **Custom themes** from `~/.config/lightterm/themes/*.ini`, listed in the
  preferences dialog next to the built-in themes.
- **Configurable key bindings** in the config file, with conflict
  detection and a way to reset to defaults.
- **Live reload:** saving `lightterm.ini` applies changes to open windows
  without a restart.
- **Profiles:** named setting sets started with `lightterm --profile NAME`,
  for example different font sizes and themes for work and personal use.

Exit criteria: tests cover theme parsing, key binding conflicts, reload and
profiles; the man page and both READMEs explain each feature.

## 2.3.0 – Appearance

Goal: let the window fit the desktop.

- **Window opacity.** A setting such as `opacity=0.95` makes the terminal
  background see-through when the compositor supports it. Text and cursor
  stay fully opaque. Without compositor support, the window stays opaque.
- **Window padding.** Make the inner padding around the text adjustable
  with a setting. The defaults stay the same.
- **Theme preview.** The theme picker shows a small preview of the
  foreground, background and all 16 palette colors, with a filter field for
  long lists.

Exit criteria: config validation tests cover the new ranges; smoke tests
cover the opaque fallback; the harness checks buffer alpha values; memory
and paint time stay within the budget.

## 2.4.0 – Terminal compatibility

Goal: closer behavior to xterm for programs that query the terminal.

- **Terminfo.** Ship and install terminfo entries for LightTerm, with a
  `term_name` setting for the `TERM` value given to child shells (default
  unchanged) so remote hosts without the entry still work.
- **Underline styles and colors.** SGR `4:0` to `4:5` (none, straight,
  double, curly, dotted, dashed) and underline color with SGR `58` / `59`.
- **Palette and status queries.** OSC 4 and OSC 104 to set and reset
  palette entries, DECRQSS for SGR and cursor style, and XTGETTCAP for
  terminfo capabilities.

Exit criteria: unit tests cover each new sequence and its limits; fuzzing
includes them; the release notes list the sequence support compared with
xterm.

## 2.5.0 – Shell integration

Goal: shell integration without manual edits.

- **Setup helper.** `lightterm --install-integration [bash|zsh|fish|nu]`
  adds one source line to the right rc file after a confirmation, keeps a
  backup, and does nothing if the line is already there.
  `--remove-integration` removes it. The `$LIGHTTERM` guard keeps other
  terminals unaffected.
- **More shells.** Add an integration script for nushell and document how
  to write one for another shell using the OSC 7 and OSC 133 sequences.
- **Richer prompt marks.** Use the exit status from OSC 133;D to tell an
  idle prompt from a running command. Close confirmation and background
  notifications use this state.

Exit criteria: the helper is tested on temporary home directories for each
shell; shell scripts pass a syntax check in CI; the existing prompt jump
and copy-output checks still pass.

## 2.6.0 – Keyboard access and scale

Goal: use every part of LightTerm without a mouse.

- **Keyboard navigation.** Tab and Shift+Tab move focus through the
  preferences dialog, menus, dropdowns, the search bar and the paste
  confirmation. Space and Enter activate, Esc closes, arrow keys move in
  lists. A visible focus ring shows where input goes.
- **UI scale.** A `ui_scale` setting scales the header, menus, dialogs and
  search bar separately from the terminal font size. On Wayland it
  multiplies the compositor scale.
- Screen-reader support (AT-SPI) is not part of this release; it is
  evaluated for after 3.0.0.

Exit criteria: smoke tests drive every dialog and menu with the keyboard
only on both backends; UI scale is checked at 100%, 150% and 200% for
clipping and overlap.

## 2.7.0 – Fast under load

Goal: stay responsive while a program writes a lot of output.

- **Responsive input.** Limit the work per event-loop turn so keys, the
  pointer and window redraws are handled between reads. Typing and
  scrolling stay responsive while a command writes hundreds of megabytes.
- **Cheaper scrollback.** Time-slice compression and the first-time
  compaction when the terminal is busy, so a large scrollback does not
  block painting or input.
- **Stress benchmarks.** Add cases for sustained output (for example `yes`
  for a few seconds), 8 panes, search in a full scrollback and an
  image-heavy scrollback. Report key-to-paint latency, peak memory and idle
  CPU. Compare with the 1.2 baseline.

Exit criteria: the release notes record before and after numbers; latency
meets the budget set at the start of the release; memory and test time do
not regress.

## 2.8.0 – Session server preview (opt-in)

Goal: try the 3.0 process model without changing the default.

- **Opt-in server.** A flag such as `--experimental-session` starts the
  session server, and windows attach to a named session. The `sessions`,
  `attach`, `detach` and `kill` commands work as experimental commands.
  Without the flag, LightTerm behaves exactly as in 2.7.
- **Socket security.** A per-user socket in `$XDG_RUNTIME_DIR` (or a
  private directory under `/tmp`), mode 0600, with the peer user ID
  checked and a bounded message format. A hostile client gets an error and
  cannot control a session.
- **Lifecycle.** Clear rules for when the server exits: no clients and no
  running sessions, logout, or an explicit kill. No orphaned processes.
  Layout and directories are saved on disk as today.
- **Tests.** The Xvfb smoke test and the fake Wayland compositor cover
  start, detach, attach, kill and server shutdown. Memory is measured with
  one and three attached windows.

Exit criteria: a running process survives its window closing with the flag;
installs without the flag are unchanged; security tests cover the socket;
the docs describe the preview as experimental.

## 2.9.0 – Preparation for 3.0

Goal: finish 3.0 without surprises.

- **Stabilize the server.** Fix all issues from the 2.8 preview. The server
  path runs in CI on every push, but the flag stays opt-in until 3.0.0
  flips the default.
- **Finish migration.** Complete the session file migration and add the
  config keys for detach behavior with safe defaults. Document every 3.0
  config change in the release notes.
- **Full verification.** Run the complete test matrix on real GNOME, KDE
  Plasma and Sway desktops with both X11 and Wayland; finish fuzzing and
  security passes; update the READMEs, man pages and this roadmap. No new
  features.

Exit criteria: every 3.0.0 exit criterion passes behind the flag; only the
default switch and the final documentation remain for 3.0.0.

## 3.0.0 – Persistent sessions (breaking)

Goal: close the window without killing the work.

- **Session server.** One background process per user owns the terminals,
  scrollback and layout. Windows connect to it over a Unix socket in
  `$XDG_RUNTIME_DIR` with owner-only permissions.
- **Detach and attach.** Closing a window detaches it; the shells, builds
  and editors keep running. `lightterm sessions` lists sessions,
  `lightterm attach NAME` opens a new window on a session, and
  `lightterm kill NAME` ends one. Closing a window and ending a session are
  separate actions with separate shortcuts and menu items.
- **Crash recovery.** The server keeps the layout and directories on disk,
  so a restarted server restores tabs, panes and directories, as session
  restore does today. Running programs survive a closed window, not a
  server crash.
- **Stay light.** Still one server process for all windows, with compressed
  scrollback that can be shared by attached windows. Idle memory and CPU
  stay within the budget.
- **Breaking:** the process model and the session file format change, and
  new config keys control when a session ends. Automatic migration from the
  1.x session file is included.
- **Stretch goal, not required for 3.0.0:** attach to a session from another
  machine over SSH socket forwarding.

Exit criteria: a running process keeps running after its window closes and
shows the same output after reattach; tests cover detach, attach, kill and
socket permissions; hostile clients on the socket cannot read or control
another user's session; both X11 and Wayland smoke tests cover the new
commands.

## Work that runs through all releases

- **Testing.** Extend the Xvfb smoke test and the Wayland fake compositor
  for each new feature. Keep sanitizers, fuzzing and security tests in CI.
  Repeat the real-desktop checklist before every minor release and record
  the result in the release notes.
- **Performance budget.** Keep starter memory, full-scrollback memory,
  idle CPU and key-to-paint latency in the benchmark table. Review the
  budget before each minor release and explain any increase.
- **Packaging.** Build the Debian package for every release. In the 2.x
  line, evaluate a Flatpak on Flathub and a community package for Fedora or
  Arch, if the dependency set stays small.
- **Documentation.** Keep README.md, README.sv.md, the man pages and the
  release notes in sync with the code. Keep this roadmap updated as scope
  moves.
- **Security.** Review each new surface with adversarial tests before
  release: image parsers, the session socket, config migration and custom
  theme files.

## Out of scope through 3.0.0

- Windows, macOS and other non-Linux systems.
- GTK, VTE, GLib, Electron or CSS/JavaScript theming.
- A built-in scripting language. Shell integration and escape sequences
  cover automation.
- Screen-reader support through 3.0.0. 2.6.0 covers keyboard-only use and
  UI scale.

## Risks and open questions

- Reflow conflicts with trimmed and compressed scrollback rows. It needs
  wrap flags and the original width; measure the memory effect before
  committing to the storage format.
- Rich text attributes in 2.4.0 (underline styles and colors) do not fit in
  the current 8-byte cell. Evaluate an extra attribute byte or a side table
  and measure the memory cost.
- Color emoji and inline images add code, memory and security surface. Keep
  them behind limits and measure them.
- Input methods and HiDPI depend on compositor support. Every new protocol
  needs a graceful fallback.
- The unified entry point in 2.0.0 could pull both X11 and Wayland
  libraries into every installation. The design review must pick between
  one binary and a launcher plus two backends.
- The session server changes the process model. It needs clear socket
  security, a clean shutdown path and no orphaned processes.
- There are no dates for a reason. Cut scope before quality.
