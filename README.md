# win

WINdow manager, should work on any linux distro

## Screenshots
<img width="1920" height="1080" alt="sc-2026-12-08_16-10-17" src="https://github.com/user-attachments/assets/195c033a-74f2-4676-a65a-afa973384e83" />
<img width="1920" height="1080" alt="sc-2026-12-08_16-10-30" src="https://github.com/user-attachments/assets/392e1044-e903-4927-bf80-1749d03d062e" />
<img width="1920" height="1080" alt="sc-2026-12-08_16-10-35" src="https://github.com/user-attachments/assets/4b2571a6-6702-4fb8-a595-b0696c2cabc8" />
<img width="1920" height="1080" alt="sc-2026-12-08_16-35-03" src="https://github.com/user-attachments/assets/ce2c39fd-ed69-4ece-a793-d920feac3c49" />


## Dependencies
```
gcc/clang
make
wlroots-0.20
libxbcommon
pixman
libdrm
pango
elogind/systemd
libpng16
wayland
wayland-protocols
wayland-scanner
pam
dbus
polkit
grim
wl-clipboard
ffmpeg
librsvg
pipewire
wireplumber
pulseaudio-utils/pipewire-pulse
networkmanager
power-profiles-daemon
xwayland-satellite
fish
```

Some of them are optional, like power-profiles-daemon or xwayland-satellite, but in case u want all functions please install all listed here dependencies

## Installation

```bash
git clone https://github.com/mc0vafla/win.git
cd win
make
```
Copy binary file either to /usr/bin or /usr/local/bin or ~/.local/bin. To run it use "dbus-run-session win"
