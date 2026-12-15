# Changelog

All notable changes to this project are documented here.

The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and the project uses [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Added

- Release workflow now creates a release when `VERSION` changes on `main`, and also builds assets for published releases or pushed version tags.
- Optional mission title from ViceHook story-flow status and INI switches for mission, wanted, combat, vehicle, and character display.

- Repository setup: license, contributing guide, code of conduct, security policy, issue and pull request templates, and CI build and release workflows.

## [0.1.0] - 2026-12-14

First integration milestone.

### Added

- ViceHook 0.9.1 `.asi` plugin loaded through `ViceHookOnLoad`, using ViceHook's script fiber for native calls.
- Discord IPC client over named pipes with handshake and `SET_ACTIVITY` updates.
- Session elapsed timer that starts when the plugin loads.
- Activity states: exploring, driving, in combat and wanted level (stars).
- Configurable Lucia and Jason model hashes in `GTA6DiscordRPC.ini`, with model-change logging for hash discovery.
- Automatic reconnect when Discord is unavailable or disconnects.
- Detailed IPC diagnostics in `ViceHook.log` and bounded waits for the handshake and activity acknowledgement.

[Unreleased]: https://github.com/ItsMarwan/GTA6DiscordRPC/compare/v0.1.0...HEAD
[0.1.0]: https://github.com/ItsMarwan/GTA6DiscordRPC/releases/tag/v0.1.0
