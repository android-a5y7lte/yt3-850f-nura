#!/bin/sh
# Install the n72-launcher PoC on the YT3-850F as a throwaway session next to
# Phosh and Capyloon. Nothing of Phosh/Capyloon is changed.
#   usage: sh install-n72-poc.sh            (expects n72-poc + n72-sway.config beside it)
#          sh install-n72-poc.sh --remove
[ "$(hostname)" = "yt3-850f" ] || { echo "STOP: this is not the tablet, nothing was changed"; exit 0; }
HERE=$(cd "$(dirname "$0")" && pwd)

if [ "$1" = "--remove" ]; then
  sudo rm -rf /opt/n72-launcher /usr/share/wayland-sessions/n72-poc.desktop
  echo "n72 PoC removed."
  exit 0
fi

[ -f "$HERE/n72-poc" ] || { echo "n72-poc binary not found beside this script"; exit 0; }

# Runtime libs (already present via sway, added here just in case). Refuse if it
# would drag in core package changes.
PK="wayland-libs-client wayland-libs-cursor libxkbcommon"
up=$(apk add --simulate $PK 2>&1 | grep -iE "upgrading|purging" | grep -iE "musl|busybox|apk-tools|systemd|pam|mesa|wlroots|sway|linux-")
[ -z "$up" ] || { echo "NOT installing (would change core packages):"; echo "$up"; exit 0; }
sudo apk add $PK 2>&1 | tail -2

sudo mkdir -p /opt/n72-launcher /usr/share/wayland-sessions
sudo cp "$HERE/n72-poc" /opt/n72-launcher/n72-poc
sudo cp "$HERE/n72-sway.config" /opt/n72-launcher/n72-sway.config
sudo cp "$HERE/n72-session" /opt/n72-launcher/n72-session 2>/dev/null || true
sudo chmod +x /opt/n72-launcher/n72-poc /opt/n72-launcher/n72-session 2>/dev/null
printf '[Desktop Entry]\nName=n72 PoC\nComment=LVGL/Wayland launcher test\nExec=/opt/n72-launcher/n72-session\nType=Application\nDesktopNames=n72\n' \
  | sudo tee /usr/share/wayland-sessions/n72-poc.desktop >/dev/null

echo "--- missing libraries (empty = good) ---"
ldd /opt/n72-launcher/n72-poc 2>&1 | grep -i "not found" || true
echo "Installed. Reboot, pick 'n72 PoC' at the login screen. Logs: \$XDG_RUNTIME_DIR/n72-session.log"
