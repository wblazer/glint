# Glint

A small Wayland recorder. Drag an area, talk through a change, draw on the screen, then paste the finished file. No transcription, account, or upload.

![Glint’s floating controls, live level meter and pen palette above a hand-drawn circle on a landscape](data/recording.png)

## Run

Built for **Umbriel on x86-64 Linux**. Add the window rule below before recording so the strip stays on top and out of the video.

```sh
nix run github:wblazer/glint -- --output-dir "$HOME/Videos/Recordings" toggle
```

Glint always opens setup first. Drag to select; drag inside to move, or pull an edge or corner to resize. Switch to **Screen** and click an output for the whole display, or pick a **Window** from the list. **Audio** makes a standalone M4A note.

In **Area** and **Screen**, click the arrow beside **Record** to hide the cursor in the video. It starts on. Your local pointer and ink are unaffected. Umbriel omits the cursor from isolated **Window** captures.

Both audio inputs start off for video. Pick a microphone, a speaker monitor, or both. Audio mode selects the first available mic if neither is on. The speaker monitor records **all** sound sent to that device, even in window mode.

Press **Record** or Enter. The dot, clock and optional level meter indicate a live recording. Drag the grip to move the strip. Use the pen for six colors, three line widths, undo, clear and a dotted whiteboard. Switch back to the pointer to put away the board and interact through your marks. Right-click or Escape also leaves drawing mode; Ctrl+Z undoes a stroke while drawing.

Stop with the square or a shortcut. Glint finishes and checks the recording before publishing it, then copies a `text/uri-list` file reference. **Show file** opens the file manager for apps that don’t accept file pastes. Moving or deleting the original breaks its clipboard link.

## Shortcuts and configuration

Bind commands in your compositor. No background service is needed.

| Command | Action |
| --- | --- |
| `glint` or `glint toggle` | Open area setup, dismiss it, or finish a live recording |
| `glint start` | Open setup without stopping a recording |
| `glint audio` | Open audio setup or finish a live audio note |
| `glint draw` | Toggle ink while recording video |
| `glint stop` | Finish recording or close setup |
| `glint cancel` | Close setup. Already-live recordings are saved, never discarded. |

`--output-dir PATH` overrides `GLINT_OUTPUT_DIR`, then `~/Videos/Recordings`. Set the environment variable for launcher and key bindings to share a directory. Video is H.264 MP4, targeting 30 fps; audio is AAC, 48 kHz.

In Umbriel’s TOML:

```toml
[[window_rule]]
match.app_id = "^io\\.github\\.glint\\.Recorder$"
default_floating = true
default_pinned = true
default_position = { anchor = "top", x = 0, y = 12 }
border_width = 0
outer_border_width = 0
corner_radius = 0
title_bar = "off"
shadow = false
block_capture = true
```

Only the controls are a regular window. Ink uses the separate `glint-ink` layer. Without a compositor exclusion rule, **controls can appear in screen and area captures**.

## Compatibility and privacy

- Glint uses Wayland `ext-image-copy-capture-v1` directly, with shared memory, not the desktop portal. It needs layer shell, a session bus, and a compositor that grants these protocols. It doesn’t bypass compositor restrictions. No X11 or portal fallback.
- Area mode reads a single output and crops inward before encoding. The readout uses logical pixels; physical video dimensions may differ with scaling. Rotated outputs aren’t supported. Screen and area recordings include anything visible inside the frame, including notifications.
- Window mode requires the compositor’s foreign-toplevel list and a **toplevel capture source**. It never substitutes a screen rectangle. On Umbriel, window geometry from IPC lets Glint composite normalized strokes onto the isolated stream. Closing or resizing the source ends the clip. Window ink is unavailable without matching geometry.
- Use PulseAudio or PipeWire’s Pulse server. Device lists are read at launch. Restart Glint after changing devices. If the meter says **Quiet**, check your input and mute state.
- The compositor rule and IPC are Umbriel-specific. Other compositors can lack floating, dragging, ink alignment, or capture support. Check with a short, non-sensitive clip before relying on exclusion.

## Build

```sh
nix build
nix flake check
nix develop -c make check
```

The flake exports `packages.x86_64-linux.default` and `packages.x86_64-linux.glint`. It pins the Blood compiler and rebuilds its matching standard library after patching the Linux loader. The recorder doesn’t need a compiler at runtime.

The [Blood core](core/src) owns session transitions, source and audio choices, selection gestures, crop math, control layout and spring motion. It compiles to a static library with a generated C ABI. The [native host](native) connects GTK, Cairo, Wayland, PulseAudio and GStreamer. The control strip takes design inspiration from [Hex](https://github.com/anomalyco/hex); this is an independent application.

MIT. Third-party components retain their own licenses.
