#!/bin/sh
# Install the n72-ui launcher on the YT3-850F as a session next to Phosh and
# Capyloon. Self-contained: needs only the n72-ui binary beside this script.
#   usage: sh install-n72-ui.sh          (expects ./n72-ui)
#          sh install-n72-ui.sh --remove
[ "$(hostname)" = "yt3-850f" ] || { echo "STOP: this is not the tablet, nothing was changed"; exit 0; }
HERE=$(cd "$(dirname "$0")" && pwd)

if [ "$1" = "--remove" ]; then
  sudo rm -rf /opt/n72-launcher /usr/share/wayland-sessions/n72.desktop \
              /usr/share/wayland-sessions/n72-poc.desktop \
              /etc/udev/rules.d/90-n72-backlight.rules
  echo "n72-ui removed."
  exit 0
fi

[ -f "$HERE/n72-ui" ] || { echo "n72-ui binary not found beside this script"; exit 0; }

# Tools the launcher shells out to: grim (screenshots). Refuse if it would drag
# in core package changes.
PK="grim"
up=$(apk add --simulate $PK 2>&1 | grep -iE "upgrading|purging" | grep -iE "musl|busybox|apk-tools|systemd|pam|mesa|wlroots|sway|linux-")
if [ -z "$up" ]; then sudo apk add $PK 2>&1 | tail -1; else echo "skip apk add (would touch core): $up"; fi

sudo mkdir -p /opt/n72-launcher /usr/share/wayland-sessions
sudo cp "$HERE/n72-ui" /opt/n72-launcher/n72-ui && sudo chmod +x /opt/n72-launcher/n72-ui

# Backlight: let the launcher (running as the user under sway) set brightness.
# A udev rule makes the brightness node group-writable; add the user to 'video'.
printf 'SUBSYSTEM=="backlight", ACTION=="add", RUN+="/bin/chgrp video /sys/class/backlight/%%k/brightness", RUN+="/bin/chmod 664 /sys/class/backlight/%%k/brightness"\n' \
  | sudo tee /etc/udev/rules.d/90-n72-backlight.rules >/dev/null
sudo addgroup "$(id -un)" video 2>/dev/null || sudo adduser "$(id -un)" video 2>/dev/null || true
# apply now too, so it works before the next udev event
for b in /sys/class/backlight/*/brightness; do [ -e "$b" ] && sudo chgrp video "$b" && sudo chmod 664 "$b"; done
sudo udevadm control --reload 2>/dev/null || true

# sway host config + session launcher
sudo tee /opt/n72-launcher/n72-sway.config >/dev/null <<'EOF'
output * bg #101418 solid_color
output * transform 90
default_border none
focus_follows_mouse no
seat * hide_cursor 1500
xwayland disable
exec "N72_IDLE_SLEEP=0 N72_SLEEP=0 /opt/n72-launcher/n72-ui; swaymsg exit"
EOF
sudo tee /opt/n72-launcher/n72-session >/dev/null <<'EOF'
#!/bin/sh
LOG="${XDG_RUNTIME_DIR:-/tmp}/n72-session.log"; : > "$LOG"
if [ -e /dev/dri/renderD128 ]; then
  export WLR_RENDER_DRM_DEVICE=/dev/dri/renderD128
  [ -e /dev/dri/card0 ] && export WLR_DRM_DEVICES=/dev/dri/card0
else export WLR_RENDERER=pixman; fi
export XDG_SESSION_TYPE=wayland XDG_CURRENT_DESKTOP=n72
exec sway -c /opt/n72-launcher/n72-sway.config >> "$LOG" 2>&1
EOF
sudo chmod +x /opt/n72-launcher/n72-session
printf '[Desktop Entry]\nName=n72\nComment=n72-ui launcher\nExec=/opt/n72-launcher/n72-session\nType=Application\nDesktopNames=n72\n' \
  | sudo tee /usr/share/wayland-sessions/n72.desktop >/dev/null
# retire the old PoC session entry if present
sudo rm -f /usr/share/wayland-sessions/n72-poc.desktop

echo "--- missing libraries (empty = good) ---"
ldd /opt/n72-launcher/n72-ui 2>&1 | grep -i "not found" || true
echo "Installed. Reboot, pick 'n72' at the login screen."
