ROADMAP AND NOTES

## TODO:

- [X] Show member status in member sidebar
- [X] True server-side replies
- [X] Message reactions
- [X] Pinned messages
- [X] Attachment preview on message composer
- [X] Investigate latency issues
- [~] Screen sharing and webcam
- [X] Integrate RRNoise for noise cancelation.
- [~] Improve screen sharing UI and voice settings
- [ ] Allow changing screen sharing settings without stoping
- [X] Enter/exit a stream
- [ ] Flatpak releases and Windows releases (+ installer)
- [ ] Custom emojis
- [ ] Gif picker (+ when a URL is a image/gif, show it as an image/gif, not a plain URL)
- [ ] Video player for attachments and video URLs
- [ ] URL previews (embeds) and Youtube preview (will it need webviews?)
- [ ] Command pallete and go-to guild/channel. Think of VSCode's Ctrl-P or Emacs M-x
- [ ] Plugins/Applications (Slash commands, and traditional messaging bots)
- [ ] "Open with Binguschat" browser thingy
- [ ] Spell checking
- [ ] More defined design language, visual identity and design a logo

#### Low priority:
- [ ] Soundboard (client + server-side audios)
- [ ] Polls

## Bugs:

- [X] Joining a call before fully loading audio devices does not work (sometimes, it's flaky) 
  > Seems to be fixed, needs more checking
- [X] Clicking on a search result does not jump to the message, only the channel
- [ ] Notifications seems to not be working anymore, needs investigation

## Improvements (not quite bugs):
- [ ] If a user logs in (in the app) with a unverified account, then verifies it, the client assume it is not verified
- [ ] Hide information on guild settings when the user has no access to it, instead of showing disabled controls
- [X] The "X is typing..." indicator is at the bottom of the screen, making the message composer have space underneath it, which looks horrible, put it on top of the composer instead

## Server/infra plans:

- [ ] Don't run stuff plainly on Lena's computer. Explore using virtual machines and/or systemd and process/user isolation + easier deployments
- [ ] Cost analysis of cloud deployments instead of running stuff in someone's home
