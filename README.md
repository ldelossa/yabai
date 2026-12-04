<!-- GitHub is particular about HTML-like markup in Markdown. Keep the header HTML simple. -->
<p align="center">
  <img width="75%" src="assets/banner/banner.svg" alt="yabai banner">
</p>

<h1 align="center">yabai for macOS 27+</h1>

<p align="center">
  A bleeding-edge, drop-in yabai fork with native command surfaces, stack navigation, workspace status, and automatic space cleanup.
</p>

<p align="center">
  <a href="LICENSE.txt"><img src="https://img.shields.io/badge/license-MIT-green.svg" alt="MIT license"></a>
  <a href="doc/yabai.asciidoc"><img src="https://img.shields.io/badge/command-reference-blue.svg" alt="Command reference"></a>
  <img src="https://img.shields.io/badge/macOS-27%2B-black.svg" alt="macOS 27 or later">
  <a href="https://github.com/asmvik/yabai"><img src="https://img.shields.io/badge/upstream-asmvik%2Fyabai-orange.svg" alt="Upstream yabai"></a>
</p>

> [!IMPORTANT]
> This fork supports macOS 27 and later only.
> It deliberately follows the newest private macOS APIs and does not provide compatibility support for older macOS releases.

## What is this fork?

This repository is a maintained fork of [asmvik/yabai](https://github.com/asmvik/yabai) that tracks upstream development while adding a small set of native macOS workflows and interfaces.

It is intended to be a complete drop-in replacement for yabai.

The executable remains `yabai`, existing message domains and configuration files continue to work, and the launchd service and scripting-addition commands retain their upstream behavior.

The original upstream README is preserved in [README.upstream.md](README.upstream.md).

Full command details are available in the [yabai command reference](doc/yabai.asciidoc).

## Highlights

### Native command palette

The native command palette exposes common display, space, window, and runtime-setting actions through stable identifiers.

It supports keyboard navigation, search, argument entry, inline results, and confirmation for destructive actions.

<p align="center">
  <img width="760" src="assets/fork/command-palette.png" alt="Native yabai command palette">
</p>

```sh
# Open the palette on the display containing the pointer.
yabai -m action --show

# Inspect the complete action catalog as JSON.
yabai -m action --list

# Run stable actions directly from skhd or a shell.
yabai -m action --run space.choose
yabai -m action --run space.relabel
yabai -m action --run space.layout-cycle
```

The native space chooser searches workspace names, focuses existing workspaces, and creates a labeled workspace when no name matches.

The `window.scratchpad-add` action adds the previously focused window to a scratch stack: with no stack it prompts for a label (defaulting to `scratchpad`), with one stack it adds directly, and with several stacks it shows a picker. The `window.scratchpad-remove` action removes the focused window from its scratch stack and places it back in the current space layout. The `window.scratchpad-show` and `window.scratchpad-hide` actions present or hide a chosen scratch stack by label.

### Scratch stacks and native stack selector

Stack layouts and stacked BSP leaves receive a compact, clickable application-icon selector.

Scratchpad labels can hold multiple windows in one shared frame, and newly focused top-level windows automatically join the active scratch stack.

SIP-compatible behavior is experimental and defaults to `auto`.
At daemon startup, yabai reads the SIP protections relevant to loading its scripting addition (SA).
If either protection is active or the check fails, yabai selects the unprivileged backends.
If SIP permits loading the SA, yabai keeps normal backend policy even if no compatible SA is loaded.
This does not change SIP, load the SA or switch backends in response to SA failures.

```sh
# Read the effective backend policy (on or off).
yabai -m config sip-fallbacks

# Override detection, or return to the startup decision.
yabai -m config sip-fallbacks on
yabai -m config sip-fallbacks off
yabai -m config sip-fallbacks auto
```

With the mode on, scratch stacks use per-window Accessibility minimize/restore and all frame updates bypass SA-backed proxy animation.
Configured animation duration is retained, but its effective duration is zero in this mode.
With the mode off, scratch visibility requires the scripting addition; it does not silently enable the AX prototype.

The legacy, unreleased `scratchpad_visibility` selector is subordinate to `sip-fallbacks`.
`auto` follows the global mode, conflicting explicit backend selections are rejected, and querying it reports the effective backend.
It cannot enable Accessibility while `sip-fallbacks` is off or select SA ordering while it is on.

Unsupported opacity, layer, sticky, shadow, generic PiP and relative-order requests fail explicitly rather than pretending to apply.
Basic AX tiling, resizing and floating remain available without these cosmetic effects.
Workspace selection has an experimental Mission Control Accessibility backend: the chooser, island, `space --focus` and `display --space` share observed completion rather than treating an accepted action as success.
Mission Control opens visibly; an already-open user interaction, ambiguous desktop/provider, changed topology, input intervention or timeout causes a clear failure.
`display --space` may activate the selected display in this mode, unlike the normal backend's focus-preserving operation.
SIP CLI focus must not be followed by chained operations; use separate requests.
Workspace lifecycle/reordering, cross-display `space --switch`, manual MC/show-desktop toggles and generic cross-Space window transfer remain unsupported.
Automatic space cleanup is suppressed while the mode is on; no background Mission Control deletion is attempted.
Existing privileged effects are not automatically undone when changing mode.

Accessibility mode requires the normal macOS Accessibility permission and windows that support minimization.

It preserves scratch membership, shared-frame bookkeeping and MRU order, skips SA-backed frame animations, and does not minimize other windows belonging to the same application.

Minimization follows macOS Dock settings and animations, including “Minimize windows into application icon”; this is not the SA's invisible ordering operation.

Explicit scratch show/hide/label-toggle requests wait for observed per-window visibility instead of treating an accepted AX setter as completion.
They cannot be followed by chained commands; other window commands are refused while the scratch transaction is pending.
Assignment, removal and recovery retain conservative synchronous readback: assignment requires members already on the active Space (or sticky), and removal requires the selected member there.

Cross-Space scratch reveal has an experimental modern, non-SA bridged-move candidate.
Every member must be observed on the captured current desktop before any restore, frame or focus request.
Missing support, partial or unobserved movement, changed identities/desktop/input and timeout fail explicitly, preserving membership and saved restore frames.
Some windows may remain moved after failure; no atomic movement rollback or retry through a privileged/old-Space workaround is claimed.
Visibility rollback is bounded and reports observed versus incomplete state; delayed application events can still require an explicit retry.
After a failed transaction, late automatic focus/order/frame/visibility callbacks cannot re-present the stack; use an explicit successful show/hide retry before normal reconciliation or mode changes.
Focus is requested only after placement/visibility checks; acceptance of foreground focus and exact application frame dimensions are not guaranteed.

Mission Control desktop selection does not establish cross-Space window relocation.
Both native backends remain unverified on real macOS27.2.1: synthetic fixtures and compilation are not proof of actual provider hierarchy, private-move support, app animations or AX identity lifetime.
Scratch actions do not manipulate MC controls and use only the existing cached MC-state guard; close MC before a separately approved trial.

Restore all scratch members before changing `sip-fallbacks`, because a hidden stack remains tied to the backend that hid it.
Mode changes are also rejected while scratch transitions, unresolved failed transactions, window animations or asynchronous workspace/window transactions are pending.

Accessibility cannot unminimize a window that was previously ordered out by an unavailable SA.

In Accessibility mode, `window --scratchpad recover` restores only known scratch members, leaving ordinary minimized windows alone.

After a daemon restart loses membership, restore untracked minimized windows from the Dock and assign them again.

Do not use a failed toggle alone as the signal to launch another application instance, such as `toggle terminal || open ...`: an existing stack can fail to reveal because of capability or Space restrictions.

Check scratch membership separately before deciding to create a new window.

The selector supports click-to-focus, native hover previews, drag reordering, drag-out removal, and moves between stacks.

Optional auto-collapse reduces every selector to a liquid-glass edge handle until it is hovered or revealed by keyboard stack cycling.

| Collapsed edge handle | Expanded selector and preview |
|:--:|:--:|
| <img width="180" src="assets/fork/stack-selector-collapsed.png" alt="Collapsed liquid-glass stack selector handle"> | <img width="560" src="assets/fork/stack-selector-expanded.png" alt="Expanded stack selector with application icons and native preview"> |

```sh
yabai -m config stack_selector on
yabai -m config stack_selector_auto_collapse on
yabai -m config stack_selector_anchor vertical-center-left

# Override the focused stack without changing the global default.
yabai -m window --stack-selector-anchor horizontal-center-top
```

Right-clicking a selector toggles auto-collapse and opens the visual 3 by 4 anchor picker.

### Dynamic island status UI

Each display receives a native status island showing its current workspace and layout.

The built-in display merges into the physical notch, while external displays use a continuous pill.

<p align="center">
  <img width="560" src="assets/fork/dynamic-island.png" alt="Per-display yabai dynamic island">
</p>

The workspace wing opens a per-display workspace selector.

The layout wing switches the current space between stack, BSP, and float layouts.

```sh
yabai -m config status_island on
yabai -m config status_island_workspace_order alphabetical
```

### Automatic empty-space cleanup

The native space cleaner removes empty, non-visible user spaces after windows move, windows close, or the visible workspace changes.

It preserves the currently visible workspace and the final user workspace on every display.

```sh
yabai -m config space_cleaner on
```

### macOS 27 scripting-addition support

This fork updates yabai's private-API and scripting-addition integration for macOS 27 and later.

Space creation, destruction, movement, focus, display placement, and animation control use the same public yabai commands as upstream.

## Fork option reference

### Action domain

| Command | Accepted values |
|:--|:--|
| `yabai -m action --show` | Opens the searchable action catalog. |
| `yabai -m action --list` | Returns every valid action identifier and its argument requirements as JSON. |
| `yabai -m action --run <ACTION_ID> [ARGUMENT]` | `<ACTION_ID>` may be any identifier returned by `--list`. Native workflow identifiers are `space.choose`, `space.relabel`, and `space.layout-cycle`. |

The layout-cycle workflow rotates through `stack`, `bsp`, and `float`.

### Global settings

| Setting | Accepted values | Default |
|:--|:--|:--|
| `stack_selector` | `on`, `off` | `off` |
| `stack_selector_auto_collapse` | `on`, `off` | `off` |
| `stack_selector_anchor` | See the anchor values below. | `vertical-center-left` |
| `status_island` | `on`, `off` | `on` |
| `status_island_workspace_order` | `index`, `alphabetical`, `creation` | `index` |
| `modal_style` | `default`, `compact` | `default` |
| `sip-fallbacks` | `auto`, `on`, `off` | `auto` |
| `scratchpad_visibility` | Legacy selector; `auto` follows `sip-fallbacks` | Effective backend |
| `space_cleaner` | `on`, `off` | `off` |

`modal_style` controls the compactness of the command palette and island menus.
`default` uses the quiet single-line list, and `compact` uses the tighter menu layout.
Palette result lists grow with their content and scroll at a screen-constrained maximum of 420 points.
Rename error details also use bounded scrolling; island workspace flyouts scroll after ten rows.

### Stack-selector anchors

The global `stack_selector_anchor` setting accepts these twelve values:

```text
vertical-top-left       vertical-center-left       vertical-bottom-left
vertical-top-right      vertical-center-right      vertical-bottom-right
horizontal-left-top     horizontal-center-top      horizontal-right-top
horizontal-left-bottom  horizontal-center-bottom   horizontal-right-bottom
```

The per-stack command accepts the same twelve anchors plus three control values:

```sh
yabai -m window --stack-selector-anchor <anchor>
yabai -m window --stack-selector-anchor next
yabai -m window --stack-selector-anchor prev
yabai -m window --stack-selector-anchor default
```

`next` and `prev` cycle through the twelve anchors.

`default` removes the focused stack's override and returns it to the global `stack_selector_anchor` setting.

### Dynamic-island selectors

The workspace menu contains the spaces belonging to that display.

The current workspace is listed first, and the remaining workspaces follow the configured `index`, `alphabetical`, or `creation` order.

The layout menu accepts `stack`, `bsp`, and `float`.

## Installation

### Homebrew

Release builds are distributed through the `ldelossa/yabai` Homebrew tap as a Formula.

```sh
brew install ldelossa/yabai/yabai
```

The installed command is still named `yabai`, so existing scripts, `skhd` bindings, configuration paths, and launchd workflows remain compatible.

### Start the service

Grant the installed `yabai` binary Accessibility permission in **System Settings → Privacy & Security → Accessibility**, then start the user service:

```sh
yabai --start-service
```

The standard service commands remain available:

```sh
yabai --start-service
yabai --restart-service
yabai --stop-service
```

### Scripting addition

The scripting addition is optional, but it is required for privileged space-management functionality such as creating, destroying, moving, and directly focusing spaces.

It has the same SIP and sudo requirements as upstream yabai.

After installing or upgrading the Formula, load the matching scripting addition with:

```sh
sudo yabai --load-sa
```

Reload it after Dock restarts, after rebooting, or after replacing the installed yabai binary.

For SIP requirements and a hash-pinned passwordless sudo rule, follow the upstream [scripting-addition installation guide](https://github.com/asmvik/yabai/wiki/Installing-yabai-%28latest-release%29#configure-scripting-addition).

## Suggested configuration

```sh
yabai -m config                                 \
    layout                       stack          \
    stack_selector               on             \
    stack_selector_auto_collapse on             \
    status_island                on             \
    status_island_workspace_order alphabetical  \
    space_cleaner                on
```

Example `skhd` bindings:

```sh
alt - a : yabai -m action --show
alt - w : yabai -m action --run space.choose
alt - r : yabai -m action --run space.relabel
alt - o : yabai -m action --run space.layout-cycle
```

## Compatibility

| Area | Compatibility |
|:--|:--|
| Binary and IPC | Uses the existing `yabai` executable and `yabai -m` message interface. |
| Configuration | Existing `yabairc`, rules, signals, queries, and selectors remain supported. |
| Keyboard bindings | Existing `skhd` commands remain supported. |
| Service management | Uses upstream `--start-service`, `--restart-service`, and `--stop-service`. |
| Scripting addition | Uses upstream `sudo yabai --load-sa` workflow with a macOS 27-compatible payload. |
| Operating system | macOS 27 and later only. |

Scripting-addition compatibility is specific to the Dock build, not just the macOS major version.
The macOS 27.3 repair is validated on build `26C5035r` with the `arm64e` Dock slice and provides workspace creation, focus, and destruction with payload `2.1.41`.
Workspace movement, the privileged window-focus entry point, and animation bypass remain disabled in this profile.
Other macOS 27.2+ Dock builds and the `arm64e.x1` slice fail closed until separately validated; the existing macOS 27.0/27.1 paths are retained.

## Upstream documentation

This fork intentionally does not duplicate the complete yabai manual.

Use these references for the full upstream feature set and configuration model:

- [Preserved upstream README](README.upstream.md)
- [Command reference](doc/yabai.asciidoc)
- [Upstream wiki](https://github.com/asmvik/yabai/wiki)
- [Upstream changelog](https://github.com/asmvik/yabai/blob/master/CHANGELOG.md)
- [Upstream project](https://github.com/asmvik/yabai)

## Maintenance model

The fork's `master` branch is maintained as a small patch stack rebased onto `upstream/master`.

Fork releases are cut from tested rebases and published separately from upstream yabai releases.

## License and attribution

This fork remains licensed under the [MIT License](LICENSE.txt).

The original yabai project, documentation, artwork, and core implementation are maintained by [asmvik/yabai](https://github.com/asmvik/yabai) and its contributors.

The fork preserves upstream copyright and attribution.
