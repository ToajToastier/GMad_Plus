# GMad+: A Garry's Mod Addon Decompiler

GMad+ unpacks Garry's Mod addon files (`.gma`). It comes as a small native Windows program with a window, plus a command-line version, both written in C++ with no installer and no runtime to install.

## License
Released under the MIT License. See `LICENSE`.

GMad+ is an independent tool and is not affiliated with or endorsed by Facepunch Studios or Garry's Mod.

## Command-Line Version

GMad+ has a command-based file, with some actions you can do with:

Examples:
 
```
GMadPlus_CLI.exe addon.gma
GMadPlus_CLI.exe addon.gma -o D:\out --only sounds --flatten
GMadPlus_CLI.exe addon.gma --only images --keep-originals
GMadPlus_CLI.exe addon.gma --list
GMadPlus_CLI.exe texture.vtf
GMadPlus_CLI.exe D:\materials -o D:\png
```
