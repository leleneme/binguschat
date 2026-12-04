ROADMAP AND NOTES

## Future plans:

- [X] Show member status in member sidebar
- [X] True server-side replies
- [ ] Message reactions
- [ ] Pinned messages
- [ ] Attachment preview on message composer
- [ ] Screen sharing and webcam
- [ ] Investigate latency issues (possibly buffering)
- [ ] Integrate RRNoise for noise cancelation.
- [ ] AppImage release, with portable libraries (use old Linux distro in Docker, maybe AlmaLinx or Debian)
- [ ] Custom emojis
- [ ] Gif picker (+ when a URL is a image/gif, show it as an image/gif, not a plain URL)
- [ ] Video player for attachments and video URLs
- [ ] URL previews (embeds) and Youtube preview (will it need webviews?)
- [ ] Command pallete and go-to guild/channel. Think of VSCode's Ctrl-P or Emacs M-x
- [ ] Plugins/Applications (Slash commands, and traditional messaging bots)
  - [ ]Discord brigde, and maybe importing messages from it
- [ ] More defined design language, visual identity and design a logo
- [ ] Proper deploys and Windows builds, + installer
  > Will need a Windows development enviroment, will explore KVM VMs, but if performance is bad, I will install Windows on my machine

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
  > Possible fix: When the client thinks the user is unverified, refresh the account everytime it does an action that needs a verified account (like trying to join a guild).
- [ ] Hide information on guild settings when the user has no access to it, instead of showing disabled controls
- [X] The "X is typing..." indicator is at the bottom of the screen, making the message composer have space underneath it, which looks horrible, put it on top of the composer instead

## Server/infra plans:

- [ ] Don't run stuff plainly on Lena's computer. Explore using virtual machines and/or systemd and process/user isolation + easier deployments (Docker/Podman?)
- [ ] Cost analysis of cloud deployments instead of running stuff in someone's home (maybe Claro will let me open port 443...)
