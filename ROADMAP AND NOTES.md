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
- [~] Hardware acceleration
  > Problems on Windows! Disabled at compile-time
- [X] Per-member voice volume
- [X] Guild picture
- [X] Custom emojis
- [ ] Gif picker (+ when a URL is a image/gif, show it as an image/gif, not a plain URL)
- [ ] URL previews (embeds) and Youtube preview (will it need webviews?)
- [ ] Video player for attachments and video URLs
- [ ] Use system keychain for tokens and other sensitive data
- [ ] Server-side client version checking
- [ ] Translations (English and Portuguese full coverage)
- [ ] Flatpak releases and Windows releases (+ installer)
- [ ] More defined design language and visual identity

### Release 0.2:

- [ ] System tray and minimize to tray (configurable)
- [ ] Command pallete and go-to guild/channel. Think of VSCode's Ctrl-P or Emacs M-x
- [ ] Plugins/Applications (Slash commands, and traditional messaging bots)
- [ ] "Open with Binguschat" browser thingy
- [ ] Spell checking
- [ ] E2EE and secure direct messaging

### Release 1.0:
- [ ] Server-side profile (nicknames, custom PFP per-server)
- [ ] Ditch LiveKit on the client-side, using libwebrtc directly and explore replacing it on the server-side also
- [ ] Soundboard (client + server-side audios)
- [ ] Polls

## Bugs:

- [X] Joining a call before fully loading audio devices does not work (sometimes, it's flaky) 
  > Seems to be fixed, needs more checking
- [X] Clicking on a search result does not jump to the message, only the channel
- [ ] Notifications seems to not be working anymore, needs investigation
- [ ] Windows build not working

## Improvements (not quite bugs):

- [ ] If a user logs in (in the app) with a unverified account, then verifies it, the client assume it is not verified
- [ ] Hide information on guild settings when the user has no access to it, instead of showing disabled controls
- [X] The "X is typing..." indicator is at the bottom of the screen, making the message composer have space underneath it, which looks horrible, put it on top of the composer instead

## Server/infra plans:

- [ ] Don't run stuff plainly on Lena's computer. Explore using virtual machines and/or systemd and process/user isolation + easier deployments
- [ ] Cost analysis of cloud deployments instead of running stuff in someone's home
- [ ] Basic monitoring with uptime and error alerts for id, guild and LiveKit
- [ ] Backups