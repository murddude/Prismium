# Prismium

Prismium is a Minecraft Java Edition launcher for Windows, macOS, and Linux. It is based on [Prism Launcher 12](https://github.com/PrismLauncher/PrismLauncher) and adds resource groups, world and server shortcuts, and appearance presets.

## Download

Find installers and portable builds on the [Releases page](https://github.com/murddude/PrismLauncher-Fork/releases).

- **Windows 11 x64** — use the `Prismium-Windows11-x64.exe` installer or the portable ZIP.
- **macOS 13 or later** — use the universal DMG for Apple Silicon and Intel. Open the disk image and drag Prismium into Applications. The ZIP contains the same app. The app is ad hoc signed and ships without Apple notarization.
- **Linux x86_64** — make the AppImage executable and launch it. A portable `.tar.gz` archive is also available.

## Features

- Groups for mods, resource packs, and shader packs. The main window supports grouped and freeform instance layouts.
- World and server shortcuts in the instance grid. Rename them, move them between groups, or show their version or server address.
- Download progress in the main window and retries for interrupted downloads that support them.
- Settings search and download icons that match the built-in icon packs.
- Instance snapshots before updates, with manual restoration from the context menu. Manual snapshots can include worlds. Restoring a snapshot without worlds preserves your current worlds.
- Controls for version, mod loader, and playtime display, instance panel placement, and custom launcher fonts.
- Built-in appearance presets, including Dark and Winter. Save, rename, and delete your own presets.
- Offline accounts, Ely.by, and custom Yggdrasil servers. Account details let you copy the UUID and multiplayer marker color. For Microsoft accounts, you can preview a Minecraft skin by player name.
- Additional mod loaders for older Minecraft versions, April Fools' versions, and experimental Horizon support on Linux x86_64.
- English and Russian translations for the added interface elements.

## Build on Linux

Clone the `fork-12-port` branch with submodules. In an existing checkout, run `git submodule update --init --recursive`. The `Prismium-source-*.tar.gz` release archive includes the submodules.

You need a C++20 compiler, CMake, Ninja, a JDK, Qt 6 with NetworkAuth and SVG, Extra CMake Modules, OpenSSL, zlib, libarchive, cmark, qrencode, toml++, and GameMode. See the [Prism Launcher build guide](https://prismlauncher.org/wiki/development/build-instructions) for platform-specific packages and tools.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX="$HOME/.local/opt/prism-launcher-fork" \
  -DLauncher_ENABLE_JAVA_DOWNLOADER=ON \
  -DLauncher_BUILD_PLATFORM=community-fork
cmake --build build --parallel
cmake --install build
```

To launch with a separate data directory, run the following command.

```sh
"$HOME/.local/opt/prism-launcher-fork/bin/prismlauncher" \
  --dir "$HOME/.local/share/PrismLauncher-Fork"
```

Prismium uses its own release tags. The base version 12.0.0 comes from the Prism Launcher source.

### Services and local assets

- `Launcher_MSA_CLIENT_ID`, `Launcher_CURSEFORGE_API_KEY`, and `Launcher_IMGUR_CLIENT_ID` are empty by default. Supply your own values when configuring CMake. Check the CMake cache when reusing an existing build directory.
- GitHub auto-updates require an update repository and an artifact name.
- Enable the Java downloader on Linux with `-DLauncher_ENABLE_JAVA_DOWNLOADER=ON`. The launcher build uses a JDK. Minecraft uses the Java version required by the selected instance.
- Prismium Lime and Ore UI are the default theme and icon pack. Choose a launcher icon or change the theme under **Appearance**.
- Open **Folders → Fonts** or **Folders → Cat Packs** to add your own assets. The public archive uses the system font and a built-in background. The [Minecraft Seven font](https://resources.download.minecraft.net/3d/3d009535ec7860c29603cd66cdb4db5c8b4aefd2) downloads without an extension. To use it and a custom background at first launch, place them in the data directory as `fonts/MinecraftSeven.ttf` and `catpacks/Minecraft Woods.png`. In an existing profile, change them under **Appearance**.
- Horizon uses a separately developed client and needs a compatible release and game resources.

## Release builds

The [Prismium Release workflow](.github/workflows/prismium-release.yml) builds and tests packages for all three platforms. Push a tag such as `prismium-v12.0.0` to publish a release after all builds pass. The release includes the source with submodules and `SHA256SUMS.txt`.

For Microsoft sign-in, set the OAuth client ID for your application in the repository variable `PRISMIUM_MSA_CLIENT_ID`. In an installed copy, enter it under **Settings → Services → Microsoft Authentication**. Restart Prismium after saving, then open **Accounts**.

For CurseForge, use a key issued for Prismium. In an installed copy, enter it under **Settings → Services → CurseForge**. To enable CurseForge in GitHub Actions builds for Windows, macOS, and Linux, set the repository secret `PRISMIUM_CURSEFORGE_API_KEY` to a key intended for distribution with the app. The build embeds it in the executable.

## Private builds with Microsoft sign-in

In a private repository, open **Actions → Prismium Release → Run workflow**, select `fork-12-port`, and enable **private-build**. The Windows, macOS, and Linux builds use the Prism Launcher client ID, as in the earlier private Windows build. Download the installers from the run's **Artifacts** section.

## Windows 11 x64 preview

Open **Actions → Fork Windows x64 → Run workflow** on GitHub. Tags matching `fork-v*-windows-preview` also start the workflow. It builds and tests the project on Windows and uploads two artifacts.

- **EXE.** Download `Prismium-Windows11-x64-EXE` and run `Prismium-Windows11-x64.exe` from the archive. It extracts the launcher into your chosen folder and adds a Start menu shortcut. The default folder is `%LOCALAPPDATA%\Programs\PrismLauncherFork`.
- **ZIP.** Download `Prismium-Windows-x64-Portable`, extract it into a separate folder, and run `prismlauncher.exe`.

The private repository build includes Microsoft sign-in, the Minecraft Seven font, and the extra themes and instance icons from `extras/windows-appearance`.

The `portable.txt` file keeps launcher data and instances in the selected folder. If runtime libraries are missing, install the [Microsoft Visual C++ x64 Redistributable](https://learn.microsoft.com/en-us/cpp/windows/latest-supported-vc-redist/). The packages are unsigned. Automatic Horizon setup is for Linux x86_64.

## License and credits

The source is available under the [project license](LICENSE). See [COPYING.md](COPYING.md) for third-party notices. Prismium builds on the work of the [Prism Launcher](https://github.com/PrismLauncher/PrismLauncher), PolyMC, and MultiMC contributors and preserves the original history and copyright notices.
