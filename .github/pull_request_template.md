## Summary

<!-- What does this change and why? -->

Closes #

## Type of change

- [ ] Bug fix
- [ ] New feature / presence field
- [ ] Game data (hashes, natives)
- [ ] Docs / repo maintenance

## Testing

Game build: <!-- e.g. 1.0.2.1 -->
ViceHook version: <!-- e.g. 0.9.1 -->

- [ ] Builds in Release with no new warnings
- [ ] Plugin loads and Rich Presence shows on Discord
- [ ] Reconnects after restarting Discord while the game runs
- [ ] No crash or hang when quitting the game

<!-- Paste relevant GTA6DiscordRPC: lines from ViceHook.log if useful. -->

## Checklist

- [ ] New native IDs or hashes are confirmed in game and commented with their source and game build
- [ ] Optional natives are checked with `nativeExists()`
- [ ] No Discord user tokens are used or logged
- [ ] `vendor/` is unchanged (or replaced with an official SDK release)
- [ ] `CHANGELOG.md` is updated for user-facing changes
