# wayshowkey

https://github.com/user-attachments/assets/857318f1-8e3f-4f85-a1a7-46986679fe53

Displays key presses on screen in supported Wayland compositors. The overlay
uses the `wlr_layer_shell_v1` protocol and is intended for screencasts,
presentations, and live demonstrations.

## Features

- Shows printable keys and named keys such as arrows, modifiers, and keypad
  keys.
- Groups repeated combinations and displays the repetition count.
- Optionally shows mouse buttons, scrolling, and modifier indicators.
- Supports HiDPI output scaling, configurable fonts, colors, margins, anchors,
  and overlay width.
- Reads evdev through a small privileged helper, then drops root privileges in
  the main process.

## Dependencies

- Cairo
- libinput
- Pango
- libudev
- Wayland client libraries
- Wayland protocols
- xkbcommon
- Meson, Ninja, and wayland-scanner (build only)

## Build

```bash
meson setup build
meson compile -C build
```

Install and enable the setuid bit required to read input devices:

```bash
sudo meson install -C build
sudo chmod a+s "$(command -v wayshowkey)"
```

The executable needs root access only while opening input devices. It creates a
privileged helper for that operation, then drops privileges in the main process.

## Nix

Add the flake as an input:

```nix
{
  inputs.wayshowkey = {
    url = "github:DreamMaoMao/wayshowkey";
    inputs.nixpkgs.follows = "nixpkgs";
  };
}
```

Enable the included NixOS module:

```nix
programs.wayshowkey = {
  enable = true;
  package = inputs.wayshowkey.packages.${pkgs.stdenv.hostPlatform.system}.default;
};
```

The module installs the program with the required setuid wrapper.

## Usage

```text
wayshowkey [-s #RRGGBB[AA]] [-F font] [-t timeout]
    [-a top|left|right|bottom] [-m margin] [-o output]
    [-l max_pixel_width] [-M] [-H mouse_height]
```

- `-s #RRGGBB[AA]`: set the accent color. Mouse shading, special-key text,
  and regular text colors are derived from it.
- `-F font`: set the font in Pango format, for example `monospace 24`.
- `-t timeout`: set the delay before old keystrokes are cleared, in
  milliseconds.
- `-a top|left|right|bottom`: anchor the overlay to an edge. This option may
  be specified twice.
- `-m margin`: set the distance from the nearest edge, in pixels.
- `-l max_pixel_width`: set the fixed overlay width, in pixels.
- `-o output`: select an output. This option is currently unimplemented.
- `-M`: show the mouse visualization.
- `-H mouse_height`: set the mouse visualization height, in pixels.

Example:

```bash
	wayshowkey -a bottom -a right -F 'Sans Bold 30' -s '#B5B520ff' -l 600 -t 500 -M 
```

## Source layout

```text
src/
├── app.c, app.h          Application lifecycle and event loop
├── config.c, config.h    Command-line configuration
├── display/              Wayland protocol and layer-surface integration
├── input/                libinput events, key history, and indicators
├── privileged/           Minimal root helper for opening input devices
└── render/               Buffers, text rendering, and mouse rendering
protocols/                Bundled Wayland protocol definitions
```

## License

This project is distributed under the GNU General Public License, version 3 or
later. See [LICENSE](LICENSE).
