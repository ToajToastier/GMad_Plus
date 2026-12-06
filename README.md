# GMad+: A Garry's Mod Addon Decompiler

GMad+ unpacks Garry's Mod addon files (`.gma`). It comes as a small native Windows program with a window, plus a command-line version, both written in C++ with no installer and no runtime to install.

## License
Released under the MIT License. See `LICENSE`.

**GMad+ IS AN INDEPENDENT TOOL CREATED BY ME AND IS NOT AFFILIATED WITH OR ENDORSED BY FACEPUNCH STUDIOS OR GARRY'S MOD.**

## Command-Line Version

GMad+ has a command-based file, with some actions you can do with:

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
