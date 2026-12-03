# Fonts

Fonts embedded in the rebound-gui executable.

At build time, `binary_to_compressed_c.cpp` (from Dear ImGui) is compiled and
used to turn the selected TTF file into a compressed C array, which is loaded
with `ImFontAtlas::AddFontFromMemoryCompressedTTF` (see `src/gui/Fonts.cpp`).

## Changing the font

Drop the `.ttf` file in this directory, then either change the default of
`REBOUND_GUI_FONT` in the top-level `CMakeLists.txt`, or override it when
configuring:

```sh
cmake -B build -DREBOUND_GUI_FONT=fonts/Roboto-Medium.ttf -DREBOUND_GUI_FONT_SIZE=15
```

Relative paths are resolved from the source directory. The font size (in
pixels, before DPI scaling) is set with `REBOUND_GUI_FONT_SIZE`.

## Licenses

- `Inter.ttf`, Copyright 2020 The Inter Project Authors (https://github.com/rsms/inter)
  (Open Font License, Version 1.1.)
- `binary_to_compressed_c.cpp`, from Dear ImGui by Omar Cornut, MIT License
  (https://github.com/ocornut/imgui).
