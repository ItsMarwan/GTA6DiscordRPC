# Security Policy

## Supported versions

Only the latest release gets security fixes.

| Version | Supported |
| ------- | --------- |
| latest  | Yes       |
| older   | No        |

## Reporting a vulnerability

Please **don't** report security problems in public issues.

Use GitHub's private reporting instead: open the repository's **Security** tab and click **Report a vulnerability**. Include:

- What the problem is and what an attacker could do with it
- Steps to reproduce it, or a proof of concept
- The plugin version, ViceHook version and game build

You should get a reply within 7 days. Once a fix is ready, a release will be published and you'll be credited unless you'd rather stay anonymous.

## Scope

In scope:

- Parsing of Discord IPC responses (`ReadPacket`, `ReadPacketWithTimeout`)
- Parsing of `GTA6DiscordRPC.ini`
- Anything that could expose a Discord user token, or crash or hang the game
- The release build and packaging workflow

Out of scope:

- Bugs in ViceHook itself: report those to https://github.com/0x000NULL/vicehook
- Bugs in the game or in Discord
- Problems that need an attacker who already controls your PC

## Notes for users

GTA6DiscordRPC never asks for your Discord token or password. If a build of this plugin, or anyone claiming to support it, asks for one, it's not genuine. Only download releases from this repository's **Releases** page.
