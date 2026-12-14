# GTA6DiscordRPC

[![Build](https://github.com/ItsMarwan/GTA6DiscordRPC/actions/workflows/build.yml/badge.svg)](https://github.com/ItsMarwan/GTA6DiscordRPC/actions/workflows/build.yml)
[![Latest release](https://img.shields.io/github/v/release/ItsMarwan/GTA6DiscordRPC?include_prereleases)](https://github.com/ItsMarwan/GTA6DiscordRPC/releases)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

> Unofficial fan project. Not affiliated with Rockstar Games, Take-Two Interactive or Discord. For single-player use only.

A native Discord Rich Presence plugin for GTA VI, built against the **ViceHook 0.9.1 Windows x64 SDK** supplied for this project.

This is the first integration milestone, not a claim that every gameplay field is already reverse-engineered. It establishes the ViceHook script plugin, Discord IPC connection, session timer, and safe fallbacks. Character model hashes and accurate mission/location extraction still need to be confirmed against the user's running game build.

## Current implementation

- ViceHook `.asi` plugin loaded through `ViceHookOnLoad`.
- Uses ViceHook's registered script fiber for GTA VI native calls.
- Connects to the local Discord desktop client through Discord IPC named pipes.
- Sends `SET_ACTIVITY` Rich Presence updates.
- Session elapsed time starts when the plugin loads.
- Detects whether the player is in a vehicle.
- Reads the player ped model hash and logs changes to `ViceHook.log`.
- Supports configurable Lucia/Jason model hashes.
- Reconnects when Discord is unavailable or disconnects.
- Logs Discord IPC discovery, connection, handshake, Rich Presence sends, acknowledgements, and Windows errors to `ViceHook.log`.
- Uses bounded waits for the Discord handshake and activity acknowledgement so a missing Discord response is reported instead of silently hanging.
- Does not invent mission names or exact neighborhood names.

## Not implemented yet

- Confirmed Lucia/Jason model hashes. They are deliberately not guessed.
- Mission title and chapter extraction. The supplied SDK exposes `flowRun`, but its exact output and the game's current story-flow identifiers need in-game verification.
- Accurate named location mapping. The SDK exposes player coordinates, but this project does not guess street/district labels.
- Driving speed, wanted level, weapon, and other optional status details.

## Build

Requirements:

- Windows 10/11 x64
- Visual Studio 2022 with **Desktop development with C++**
- CMake 3.24 or newer

Run `build.bat`, or build manually:

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release
```

Output:

```text
build/Release/GTA6DiscordRPC.asi
```

The supplied `ViceHook.lib` and SDK headers are included under `vendor/ViceHook`.

## Discord application setup

1. Open https://discord.com/developers/applications
2. Create an application named `Grand Theft Auto VI`.
3. Copy its **Application ID**.
4. Upload Rich Presence assets in the application's Rich Presence / Art Assets section:
   - `gta6` . large GTA VI artwork
   - `lucia` . Lucia portrait
   - `jason` . Jason portrait
5. Paste the Application ID into `GTA6DiscordRPC.ini`.

The asset names are case-sensitive. The application ID is public application metadata, not an account token.

## Install

1. Make sure ViceHook 0.9.1 is installed in the VODKA/LARP mods folder.
2. Copy `GTA6DiscordRPC.asi` and `GTA6DiscordRPC.ini` beside `ViceHook.dll`.
3. Start Discord desktop.
4. Launch GTA VI through VODKA/LARP.
5. Check `ViceHook.log` for `GTA6DiscordRPC` messages.

Do not place the plugin in a different mods folder from the ViceHook instance that VODKA/LARP actually loads.

## Character hash discovery

On every player-model change, the plugin writes a line similar to:

```text
GTA6DiscordRPC: Player model changed: 0x12345678
```

Switch to Lucia and Jason separately and note the corresponding hashes. Put them in the INI:

```ini
[Characters]
lucia=0xYOUR_LUCIA_HASH
jason=0xYOUR_JASON_HASH
```

Restart the game after editing the INI. The plugin then uses the matching Discord small-image key and character label.

## Presence layout

- Application: Grand Theft Auto VI
- Details: Exploring Leonida / Driving through Leonida
- State: Playing as Lucia / Playing as Jason / Story mode
- Large image key: `gta6`
- Small image key: `lucia` or `jason`
- Timestamp: current game session start

When a field is not known reliably, the plugin uses a generic fallback rather than displaying fabricated information.

## Compatibility notes

The bundled `natives.h` was generated for the Xbox Series GTA VI build identified by ViceHook as **1.0.2.1**. ViceHook's SDK comments distinguish verified natives from inferred or guide-only names. This plugin currently uses the small set of native IDs documented in the supplied SDK. If the game build or ViceHook version changes, re-check native availability.

## Troubleshooting

- **No Discord status:** use the Discord desktop client, verify the Application ID, and make sure Discord is running before or while the game is open. The updated build reports the exact IPC stage in `ViceHook.log`.
- **`No Discord IPC pipe found`:** the desktop client is not exposing its local RPC pipe. Fully quit and reopen Discord desktop, then restart the game. The browser version does not provide the local desktop IPC pipe.
- **`Discord IPC handshake failed`:** inspect the following response/error line. Confirm the numeric Application ID is correct and belongs to the application where you uploaded the assets.
- **`SET_ACTIVITY sent successfully` / `Initial SET_ACTIVITY packet sent`:** the plugin wrote the activity to Discord. If it still is not visible, check Discord Activity Privacy and whether the game is hidden from your activity status.
- **No plugin log:** verify the `.asi` is beside the `ViceHook.dll` VODKA/LARP loads. Check `ViceHook.log` for plugin load errors.
- **Generic character label:** expected until the real model hashes are added to the INI.
- **Generic location / no mission:** intentionally not guessed in this milestone.

## Download

Prebuilt builds are on the [Releases](https://github.com/ItsMarwan/GTA6DiscordRPC/releases) page. Each release has:

- **`GTA6-Discord-Rich-Presence-Mod-<version>.zip`**: get this if you're not sure. It has `GTA6DiscordRPC.asi`, `GTA6DiscordRPC.ini`, the licenses and `HOW-TO-INSTALL.txt` with easy setup steps.
- **`GTA6-Discord-Rich-Presence-Mod-<version>-ASI-and-INI-only.zip`**: just the two mod files, if you already know the setup.
- **`.sha256`** files to verify the downloads.

Copy `GTA6DiscordRPC.asi` and `GTA6DiscordRPC.ini` beside `ViceHook.dll`. `v*` releases are numbered versions; **Dev build** is rebuilt automatically from the latest commit on `main`.

Ignore the "Source code" downloads unless you want to build it yourself. Only download the plugin from this repository.

## Contributing

Bug reports, confirmed game data (character hashes, natives) and pull requests are welcome. Read [CONTRIBUTING.md](CONTRIBUTING.md) first, and see [SUPPORT.md](SUPPORT.md) for help. Report security problems privately as described in [SECURITY.md](SECURITY.md). Changes are tracked in [CHANGELOG.md](CHANGELOG.md).

## License

GTA6DiscordRPC is released under the [MIT License](LICENSE).

## Credits and licensing

This project uses the ViceHook 0.9.1 SDK and import library by Ethan Aldrich (MIT). See `vendor/ViceHook/README-ViceHook-SDK.txt`, the bundled ViceHook license and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

The Discord IPC implementation in this project is a small client implementation of Discord's local Rich Presence RPC protocol. It does not use or request a Discord user token.
