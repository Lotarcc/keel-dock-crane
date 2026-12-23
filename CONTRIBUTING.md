# Contributing

Bug reports, ideas and code are welcome. Please keep to the [code of conduct of Keel](https://github.com/Lotarcc/keel-tlc/blob/main/CODE_OF_CONDUCT.md), which also applies here. Security problems go [here](SECURITY.md).

A problem with the Mods tab, installing, or other mods belongs to [Keel](https://github.com/Lotarcc/keel-tlc/issues/new/choose).

## Build

You need Windows 10 or 11, [PowerShell 7](https://learn.microsoft.com/powershell/scripting/install/installing-powershell-on-windows), and [Visual Studio 2022 or its Build Tools](https://visualstudio.microsoft.com/downloads/) with **Desktop development with C++**.

```powershell
./build.ps1             # builds the mod
./build.ps1 -Install    # and copies it into the game; a running game loads the new version
./build.ps1 -Test       # the offline tests; no game needed
./build.ps1 -Pack       # makes the zip that players download
```

If there is a checkout of Keel next to this folder, called `keel-tlc` or `keel`, its SDK is used. Otherwise the released SDK that this mod was made for is downloaded once, and its checksum is compared. With `-Sdk <folder>` you choose one yourself.

[How it works](docs/how-it-works.md) explains the parts. The model comes from `source/crane.py` and needs [Blender](https://www.blender.org) only if you change it.

## Code

- C++20, 4 spaces, 120 columns, formatted with clang-format and the `.clang-format` in this repository.
- Comments say why, not what. Texts for players are plain and short.
- Say in the pull request how you tested it in the game: which build, what you did, what you saw. Use saves you can lose.
- Try the three things that break most easily: save and load with a moved container, switch the mod off and on while you sit in the cab (`keelctl disable DockCrane`, `keelctl enable DockCrane`), and leave to the main menu while you drive.

## What must never be in this repository

- **No files of the game**, extracted, converted or partly. Refer to them by path: `/Game/...`.
- **No dumps**: no generated headers, mappings or decompiled code of the game, and **no engine source code**.
- **No saves, crash dumps or logs** with somebody's data in them.
- **Say where an offset came from.** Whoever adds an offset into the game's or the engine's structures writes in the pull request how they found it, and adds a check that switches the feature off when it no longer fits.
- Models, pictures and sounds must be your own or have a licence that allows this. Say which.

## AI tools

Most of the code was written with AI tools. The project is directed, reviewed and tested in the game by its maintainer; the source, the tests and the build are open so that you can judge the result yourself.

You may use such tools too. You answer for what you send: you have read it, you understand it, and you have tested it.

## Licence

Your contribution is under the [MIT licence](LICENSE), like the rest. By sending it you say that you are allowed to do that.

## Making a release

For maintainers.

1. Keel comes first. GitHub builds this mod with the SDK of a published release of Keel, and a draft cannot be downloaded. So for the first release of this mod, and whenever it needs a newer Keel: publish that Keel, then set `$sdkVersion` and `$sdkHash` in `build.ps1` and `keel` in `mod.ini`. The hash is the SHA-256 of `keel-sdk-<version>.zip` in the `SHA256SUMS` of that release, not of a file you built yourself. While it is empty or wrong, nothing here builds without a checkout of Keel next to it, also not on GitHub.
2. Set `version` in `mod.ini` and give that version a section with a date in `CHANGELOG.md`.
3. When the checks on `main` are green, push a tag: `v` and the version.
4. GitHub builds and tests it, records where the file came from and prepares a draft.
5. Try the zip of the draft in the game, then publish the draft by hand.

A copy to Nexus Mods is optional and off. It needs the repository variables `NEXUS_UPLOAD` set to `true` and `NEXUS_FILE_ID`, and an environment called `nexus` with a required reviewer and the secret `NEXUSMODS_API_KEY`.
