ROADMAP AND NOTES

## Future plans:

- [X] Show member status in member sidebar
- [ ] True replies
- [ ] Screen sharing and webcam
- [ ] Investigate latency issues (possibly buffering)
- [ ] Integrate RRNoise for noise cancelation.
- [ ] AppImage release, with portable libraries (use old Linux distro in Docker, maybe AlmaLinx or Debian)
- [ ] Custom emojis
- [ ] Gif picker (+ when a URL is a image/gif, show it as an image/gif, not a plain URL)
- [ ] Video player for attachments and video URLs
- [ ] URL previews (embeds) and Youtube preview (will it need webviews?)
- [ ] Message reaction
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
- [ ] Clicking on a search result does not jump to the message, only the channel
- [ ] Notifications seems to not be working anymore, needs investigation

## Improvements (not quite bugs):
- [ ] If a user logs in (in the app) with a unverified account, then verifies it, the client assume it is not verified
  > Possible fix: When the client thinks the user is unverified, refresh the account everytime it does an action that needs a verified account (like trying to join a guild).
- [ ] Hide information on guild settings when the user has no access to it, instead of showing disabled controls

## Server/infra plans:

- [ ] Don't run stuff plainly on Lena's computer. Explore using virtual machines and/or systemd and process/user isolation + easier deployments (Docker/Podman?)
- [ ] Cost analysis of cloud deployments instead of running stuff in someone's home (maybe Claro will let me open port 443...)
