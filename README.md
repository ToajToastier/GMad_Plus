# GMad+: A Garry's Mod Addon Decompiler

GMad+ unpacks Garry's Mod addon files (`.gma`) and turns the textures inside them into PNG images. It comes as a small native Windows program with a window, plus a command-line version, both written in C++ with no installer and no runtime to install.

> "Decompile" here means unpacking the `.gma` archive. Models, maps and other assets are extracted exactly as they are stored. They are not converted back to source files.

## Features

- Extracts `.gma` addons into a normal folder tree
- Extracts only the sounds (`.wav`, `.mp3`, `.ogg`) if that is all you want
- Converts Source textures (`.vtf`) and other images (`.tga`, `.bmp`, `.jpg`, `.gif`, `.dds`) to `.png`
- Converts loose image files and whole folders of images, not just images inside addons
- Optional flat output (`sounds`, `images`, `other`) instead of the addon's folder tree
- Checks every file's checksum and skips unsafe paths such as `../`
- Remembers your settings between runs
- Drag and drop files or folders onto the window or the `.exe`

## Requirements

64-bit Windows 10 or newer for the prebuilt `.exe` files. The console version also builds on Linux.

## Quick start (window)

1. Run `GMadPlus.exe`.
2. Click **Browse...** and pick a `.gma` file, or click **Folder...** to pick a folder of images. You can also drop them onto the window.
3. Check the **Output folder**. It defaults to the folder the input came from.
4. Choose what to extract and which options you want, then click **Extract**.

Each addon is extracted into `<output folder>\<addon name>\`.

| Setting | What it does |
|---|---|
| Sounds | Extract `.wav`, `.mp3` and `.ogg` files |
| Images | Extract textures and icons |
| Everything else | Extract models, Lua, maps and all other files |
| Convert images to PNG | Turn `.vtf`, `.tga`, `.bmp`, `.jpg`, `.gif` and `.dds` into `.png` (on by default) |
| Also keep the original image files | Keep the source image next to each PNG |
| Flat folders | Put files in `sounds`, `images` and `other` instead of the addon's folder tree |

To get only the sounds, untick **Images** and **Everything else**.

### Example output

```
output/
└── my_addon/
    ├── _addon_info.txt
    ├── lua/
    │   └── autorun/
    ├── materials/
    │   └── my_addon/
    │       └── funnel.png
    ├── models/
    └── sound/
```

`_addon_info.txt` holds the addon's title, author, description and version. It is written when "Everything else" is ticked and flat folders are off.

With **Flat folders** on, the same addon looks like this:

```
output/
└── my_addon/
    ├── sounds/
    ├── images/
    └── other/
```

If two files end up with the same name, the second one becomes `name_2`, then `name_3`, and so on.

## Command line

`GMadPlus_CLI.exe <input> [more inputs] [options]`

An input can be an addon (`.gma`), a single image, or a folder of images.

| Option | Description |
|---|---|
| `-o`, `--out <folder>` | Output folder. Each addon goes into `<folder>\<addon name>`. Default: next to the input |
| `--only <list>` | What to extract: any of `sounds`, `images`, `other`, separated by commas. Default: all three |
| `--no-png` | Do not convert images to PNG |
| `--keep-originals` | Keep the original image files next to the PNGs |
| `--flatten` | Use flat `sounds`, `images` and `other` folders |
| `--list` | List the files inside an addon and exit |
| `-h`, `--help` | Show the help text |

Examples:

```
GMadPlus_CLI.exe addon.gma
GMadPlus_CLI.exe addon.gma -o D:\out --only sounds --flatten
GMadPlus_CLI.exe addon.gma --only images --keep-originals
GMadPlus_CLI.exe addon.gma --list
GMadPlus_CLI.exe texture.vtf
GMadPlus_CLI.exe D:\materials -o D:\png
```

A single image is saved as `<output>\<name>.png`. A folder of images is saved as `<output>\<folder name>\...` with the same subfolders, so `D:\materials` becomes `D:\png\materials`.

## Image conversion

### Textures (`.vtf`)

GMad+ reads the largest mip level of the first frame. Supported pixel formats:

| Group | Formats |
|---|---|
| Compressed | DXT1, DXT1 with one-bit alpha, DXT3, DXT5 |
| 8-bit color | RGBA8888, ABGR8888, ARGB8888, BGRA8888, BGRX8888, RGB888, BGR888 |
| Blue-screen | RGB888 and BGR888 with blue-screen transparency |
| Greyscale and alpha | I8, IA88, A8 |
| 16-bit packed | RGB565, BGR565, BGRX5551, BGRA5551, BGRA4444 |
| Signed and normal maps | UV88, UVWQ8888, UVLX8888 |
| High precision | RGBA16161616, RGBA16161616F (HDR, tone-mapped to 8-bit) |

Not supported: paletted `P8` textures. Textures without the alpha flags are saved without an alpha channel, which matches how the game draws them.

### Other images

| Type | Notes |
|---|---|
| `.tga`, `.bmp`, `.jpg`, `.jpeg` | Converted to PNG |
| `.gif` | First frame only |
| `.dds` | DXT1, DXT3, DXT5 and uncompressed 16, 24 and 32-bit |
| `.png` | Already PNG, extracted as is |
| `.webp` | Extracted as is, not converted |

If an image can't be converted, the original file is kept and the reason is shown in the log.

## Settings

Settings are saved in `GMadPlus.ini` next to the `.exe`:

```ini
[settings]
sounds=1
images=1
other=1
convertPng=1
keepOriginals=0
flatten=0
outputFolder=D:\out
```

Delete the file to go back to the defaults.

## Building from source

The sources are in `GMadPlus_source.zip`. Everything needed is included, apart from a compiler.

| Method | How |
|---|---|
| MinGW-w64 (g++ 9 or newer) | Run `build_mingw.bat` |
| Visual Studio | Open a Developer Command Prompt and run `build_msvc.bat` |
| Linux (console version only) | `g++ -std=c++17 -O2 main_cli.cpp gmad_core.cpp -o gmadplus_cli` |

Both Windows scripts produce `GMadPlus.exe` and `GMadPlus_CLI.exe` in the same folder.

### Project layout

| File | Purpose |
|---|---|
| `gmad_core.cpp`, `gmad_core.hpp` | The engine: addon reading, texture decoding, PNG output |
| `main_win.cpp` | The window |
| `main_cli.cpp` | The command-line program |
| `app.rc`, `app.manifest`, `app.ico` | Icon and modern Windows look |
| `stb_image.h`, `stb_image_write.h` | Third-party image reading and PNG writing |

## How it works

A `.gma` file is read in this order:

1. The magic text `GMAD` and a version byte
2. The uploader's Steam ID and a timestamp
3. A list of required content (version 2 and newer)
4. The title, description and author as text, then an addon version number
5. A file table: for each file a number, its path, its size and its CRC32, ending with a zero
6. The file contents, one after another, in table order
7. A final CRC32 for the whole file

GMad+ reads the table, then reads or skips each file's data depending on your settings, and checks each file's CRC32 as it goes.

## Limitations

- Models (`.mdl`) and maps (`.bsp`) are extracted as they are, not decompiled to source
- Workshop `.bin` downloads are LZMA-compressed and not supported. Decompress them to `.gma` first
- A single file inside an addon larger than 2 GB is not supported
- Only the first frame and largest mip of a texture are converted

## Responsible use

Only extract addons you made or have permission to use. Respect each author's license and the Steam Workshop terms.

## License

Released under the MIT License. See `LICENSE`.

GMad+ is an independent tool and is not affiliated with or endorsed by Facepunch Studios or Garry's Mod.
