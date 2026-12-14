# Contributing to GTA6DiscordRPC

Thanks for helping out. This guide explains how to report problems, share game data and send code changes.

By taking part you agree to follow the [Code of Conduct](CODE_OF_CONDUCT.md).

## Ways to help

- **Report a bug** with the *Bug report* issue form. Always include the `GTA6DiscordRPC:` lines from `ViceHook.log`.
- **Share game data** (character model hashes, native IDs, story-flow identifiers) with the *Game data / hash report* form. Data confirmed in game is the most useful contribution right now.
- **Suggest a feature** with the *Feature request* form.
- **Send a pull request** for bugs, docs or features that were discussed in an issue.

For security problems, do **not** open a public issue. Follow [SECURITY.md](SECURITY.md).

## Development setup

Requirements:

- Windows 10/11 x64
- Visual Studio 2022 with **Desktop development with C++**
- CMake 3.24 or newer
- Git

```powershell
git clone https://github.com/ItsMarwan/GTA6DiscordRPC.git
cd GTA6DiscordRPC
cmake -S . -B build -A x64
cmake --build build --config Release
```

The output is `build/Release/GTA6DiscordRPC.asi`. You can also run `build.bat`.

## Project rules

These rules keep the plugin trustworthy. Pull requests that break them will be asked to change.

1. **Don't guess game data.** Native IDs, model hashes, mission names and location names must be confirmed in game or documented by the ViceHook SDK. Put the source and game build in a code comment next to every new native ID, for example:
   ```cpp
   // GET_FOO: verified in game on build 1.0.2.1 (ViceHook 0.9.1).
   constexpr uint64_t N_GET_FOO = 0x...ull;
   ```
2. **Check every optional native with `nativeExists()`** before calling it, and fall back to a generic presence when it's missing.
3. **Never use, request or store Discord user tokens.** The plugin talks only to the local Discord desktop client through IPC with a public Application ID.
4. **Don't block the game script fiber.** Discord I/O stays on the RPC worker thread. Script code only reads game state and publishes it under `g_presenceMutex`.
5. **Log useful diagnostics** through `RpcLog()` / `logLine()` with the `GTA6DiscordRPC:` prefix. Don't log anything secret.
6. **Don't modify `vendor/`.** Update the SDK only by replacing it with an official release.

## Code style

- C++20, MSVC, warnings at `/W4` with no new warnings.
- 4 spaces, no tabs, LF line endings in source files (see `.editorconfig`).
- Source files are UTF-8.
- Keep functions small and name them in `PascalCase`, constants as `kName` or `N_NATIVE_NAME`, globals as `g_name`.

## Testing your change

There are no automated in-game tests, so please check by hand and describe what you tested in the pull request:

- [ ] Builds in Release with no new warnings.
- [ ] Plugin loads (`GTA6DiscordRPC: loaded.` in `ViceHook.log`).
- [ ] Rich Presence shows up on your Discord profile.
- [ ] Reconnects after you quit and reopen Discord while the game runs.
- [ ] No crash or hang when you quit the game.

## Commits and pull requests

1. Fork the repo and create a branch from `main` (for example `fix/reconnect-loop`).
2. Keep each pull request to one topic.
3. Write short commit messages in the imperative mood, for example `Add wanted level to presence`.
4. Add a line under **Unreleased** in [CHANGELOG.md](CHANGELOG.md) for changes users will notice.
5. Fill in the pull request template. CI must pass before merging.

By contributing, you agree that your contributions are licensed under the project's [MIT License](LICENSE).
