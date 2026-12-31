ROADMAP AND NOTES

## TODO:

### Release 0.1:

- [X] Show member status in member sidebar
- [X] True server-side replies
- [X] Message reactions
- [X] Pinned messages
- [X] Attachment preview on message composer
- [X] Investigate latency issues
- [X] Screen sharing and webcam
- [X] Integrate RRNoise for noise cancelation.
- [X] Improve screen sharing UI and voice settings
- [X] Enter/exit a stream
- [X] QtWidgets -> QML rewrite
- [X] Allow changing screen sharing settings without stoping
- [X] Per-member voice volume
- [X] Guild picture
- [X] Custom emojis
- [~] Ditch LiveKit on the client-side, using libwebrtc directly and explore replacing it on the server-side also
  - [X] Everything works
  - [X] Hardware acceleration on Linux (VA-API and NVENC)
  - [~] Windows support (Almost done, missing hardware acceleration)
- [X] Gif picker (+ when a URL is a image/gif, show it as an image/gif, not a plain URL)
- [X] URL previews (embeds) and Youtube preview (will it need webviews?)
  > Decided to not include Youtube video watching in embeds, but thumbs show up
- [X] Video player for attachments and video URLs
- [X] Server-side client version checking
- [ ] Translations (English and Portuguese full coverage)
- [ ] System tray and minimize to tray (configurable)
- [ ] Command pallete and go-to guild/channel. Think of VSCode's Ctrl-P or Emacs M-x
- [ ] Plugins/Applications (Slash commands, and traditional messaging bots)
- [ ] "Open with Binguschat" browser thingy
- [ ] Spell checking
- [ ] More defined design language and visual identity
- [ ] Flatpak releases and Windows releases (+ installer)

### Release 1.0:
- [ ] Use system keychain for tokens and other sensitive data
- [ ] Server-side profile (nicknames, custom PFP per-server)
- [ ] Soundboard (client + server-side audios)
- [ ] Polls
- [ ] E2EE and secure direct messaging

## Bugs:

- [ ] Notifications seems to not be working anymore, needs investigation

## Improvements (not quite bugs):

- [ ] If a user logs in (in the app) with a unverified account, then verifies it, the client assume it is not verified
- [ ] Hide information on guild settings when the user has no access to it, instead of showing disabled controls

## Server/infra plans:

- [ ] Don't run stuff plainly on Lena's computer. Explore using virtual machines and/or systemd and process/user isolation + easier deployments
- [ ] Cost analysis of cloud deployments instead of running stuff in someone's home
- [ ] Basic monitoring with uptime and error alerts for id, guild and LiveKit
- [ ] Backups