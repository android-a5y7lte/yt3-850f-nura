#!/bin/sh
# Install the n72-ui launcher on the YT3-850F as a session next to Phosh and
# Capyloon. Self-contained: needs only the n72-ui binary beside this script.
#   usage: sh install-n72-ui.sh          (expects ./n72-ui)
#          sh install-n72-ui.sh --remove
[ "$(hostname)" = "yt3-850f" ] || { echo "STOP: this is not the tablet, nothing was changed"; exit 0; }
HERE=$(cd "$(dirname "$0")" && pwd)
ME=$(id -un)

if [ "$1" = "--remove" ]; then
  sudo rm -rf /opt/n72-launcher /usr/share/wayland-sessions/n72.desktop \
              /usr/share/wayland-sessions/n72-poc.desktop \
              /usr/share/n72-ui/apps /usr/bin/n72-retro-launch \
              /etc/udev/rules.d/90-n72-backlight.rules
  echo "n72-ui removed."
  exit 0
fi

[ -f "$HERE/n72-ui" ] || { echo "n72-ui binary not found beside this script"; exit 0; }

# apk helper: install PKG only if it would not upgrade/purge core system bits.
apk_try() {
  up=$(apk add --simulate "$1" 2>&1 | grep -iE "upgrading|purging" | \
       grep -iE "musl|busybox|apk-tools|pam|mesa|wlroots|^.*sway|linux-")
  if apk add --simulate "$1" >/dev/null 2>&1 && [ -z "$up" ]; then
    sudo apk add "$1" >/dev/null 2>&1 && { echo "  + $1"; return 0; }
    echo "  ! $1 (install failed)"; return 1
  fi
  [ -n "$up" ] && echo "  - $1 (would touch core: skipped)" || echo "  - $1 (unavailable)"
  return 1
}

echo "Installing extra programs (best effort)..."
apk_try curl          # weather fetch (open-meteo)
apk_try grim          # screenshots (Paint/shade)
apk_try mpv           # YT Player, camera monitor, radio
BROWSER=""
for b in firefox-esr firefox chromium epiphany; do apk_try "$b" && { BROWSER="$b"; break; }; done
TERM=""
for t in foot kgx alacritty xterm; do apk_try "$t" && { TERM="$t"; break; }; done

sudo mkdir -p /opt/n72-launcher /usr/share/wayland-sessions /usr/share/n72-ui/apps
sudo cp "$HERE/n72-ui" /opt/n72-launcher/n72-ui && sudo chmod +x /opt/n72-launcher/n72-ui
# Let the launcher (as the user) restart/power off: allow just those via sudo, no password.
printf '%s ALL=(root) NOPASSWD: /sbin/reboot, /sbin/poweroff, /sbin/halt\n' "$ME" \
  | sudo tee /etc/sudoers.d/n72-power >/dev/null
sudo chmod 440 /etc/sudoers.d/n72-power
echo "  power/restart enabled"

# The launcher's state/wallpaper dir, writable by whoever runs the session.
sudo mkdir -p /var/lib/n72 && sudo chown "$ME" /var/lib/n72 2>/dev/null || true

# Backlight: let the launcher (running as the user under sway) set brightness.
printf 'SUBSYSTEM=="backlight", ACTION=="add", RUN+="/bin/chgrp video /sys/class/backlight/%%k/brightness", RUN+="/bin/chmod 664 /sys/class/backlight/%%k/brightness"\n' \
  | sudo tee /etc/udev/rules.d/90-n72-backlight.rules >/dev/null
sudo addgroup "$ME" video 2>/dev/null || sudo adduser "$ME" video 2>/dev/null || true
for b in /sys/class/backlight/*/brightness; do [ -e "$b" ] && sudo chgrp video "$b" && sudo chmod 664 "$b"; done
sudo udevadm control --reload 2>/dev/null || true

# ---------------------------------------------------------------- helpers
# Camera monitor: an RTSP/HTTP URL in ~/.config/n72-camera.url, else /dev/video0.
sudo tee /opt/n72-launcher/n72-camera >/dev/null <<'EOF'
#!/bin/sh
URL=$(cat "$HOME/.config/n72-camera.url" 2>/dev/null)
[ -n "$URL" ] && exec mpv --fs --no-osc --profile=low-latency "$URL"
[ -e /dev/video0 ] && exec mpv --fs --no-osc av://v4l2:/dev/video0
for t in foot kgx alacritty xterm; do command -v $t >/dev/null 2>&1 && \
  exec $t -e sh -c 'echo "No camera set. Put an RTSP/HTTP URL in ~/.config/n72-camera.url"; echo; echo "Press Enter to close"; read x'; done
EOF
# Online radio: streams in ~/.config/n72-radio.m3u (first is played).
sudo tee /opt/n72-launcher/n72-radio >/dev/null <<'EOF'
#!/bin/sh
L="$HOME/.config/n72-radio.m3u"
if [ ! -f "$L" ]; then mkdir -p "$HOME/.config"; printf '%s\n' \
  'https://ice1.somafm.com/groovesalad-128-mp3' \
  'https://ice1.somafm.com/dronezone-128-mp3' > "$L"; fi
exec mpv --no-video --force-window=no --loop-playlist=inf "$L"
EOF
sudo chmod +x /opt/n72-launcher/n72-camera /opt/n72-launcher/n72-radio

# ---------------------------------------------------------- app tiles (.app)
appmani() {  # name  icon  color  exec...
  sudo tee "/usr/share/n72-ui/apps/$1.app" >/dev/null <<EOF
name=$1
icon=$2
color=#$3
exec=$4
EOF
}
[ -n "$BROWSER" ] && appmani Browser web 1a73e8 "$BROWSER"
[ -n "$TERM" ]    && appmani Terminal terminal 37474f "$TERM"
appmani Camera video 546e7a /opt/n72-launcher/n72-camera
appmani Radio music 8e24aa /opt/n72-launcher/n72-radio

# ------------------------------------------------------------------- games
# RetroArch + a launch shim the Games page calls (/usr/bin/n72-retro-launch).
echo "Games:"
if apk_try retroarch; then
  for c in libretro-nestopia libretro-snes9x libretro-gambatte libretro-mgba \
           libretro-genesis-plus-gx libretro-pcsx-rearmed; do apk_try "$c"; done
  sudo tee /usr/bin/n72-retro-launch >/dev/null <<'EOF'
#!/bin/sh
# n72-retro-launch [--rot N] ROM : RetroArch, core chosen by extension.
[ "$1" = "--rot" ] && shift 2
rom="$1"; ext=$(printf '%s' "${rom##*.}" | tr 'A-Z' 'a-z'); core=""
for d in /usr/lib/libretro /usr/lib/retroarch/cores /usr/lib32/libretro; do
  [ -d "$d" ] && CD="$d" && break; done
pick(){ for n in "$@"; do [ -f "$CD/${n}_libretro.so" ] && { core="$CD/${n}_libretro.so"; return; }
                        [ -f "$CD/$n.so" ] && { core="$CD/$n.so"; return; }; done; }
case "$ext" in
  nes|fds|unf|unif) pick nestopia fceumm quicknes ;;
  sfc|smc|fig|swc) pick snes9x snes9x2010 ;;
  gb|dmg|gbc) pick gambatte sameboy ;;
  gba) pick mgba vbam ;;
  md|gen|smd|bin|sms|gg|sg|32x) pick genesis_plus_gx picodrive ;;
  cue|chd|pbp|m3u|ccd|iso) pick pcsx_rearmed ;;
  zip) pick fbneo mame2003_plus ;;
esac
[ -n "$core" ] || { echo "no libretro core for .$ext in $CD"; exit 1; }
RA=$(command -v retroarch || echo /usr/sbin/retroarch)
[ -x "$RA" ] || RA=/usr/bin/retroarch
exec >>/tmp/n72-retro.log 2>&1
echo "=== $(date) $RA -L $core $rom ==="
exec "$RA" -L "$core" "$rom"
EOF
  sudo chmod +x /usr/bin/n72-retro-launch
  echo "  RetroArch ready."
else
  echo "  RetroArch not available from apk here; Games page will stay empty."
fi
sudo mkdir -p /root/Games && sudo chmod 755 /root /root/Games 2>/dev/null || true

# A fetcher for free, open-source homebrew ROMs, straight from GitHub releases.
sudo tee /opt/n72-launcher/n72-get-games >/dev/null <<'EOF'
#!/bin/sh
# Download free, open-source homebrew games into /root/Games from GitHub.
# Re-run any time to update to the latest build.  usage: sudo n72-get-games
[ "$(id -u)" = 0 ] || exec sudo "$0" "$@"
D=/root/Games; mkdir -p "$D"; chmod 755 /root "$D" 2>/dev/null || true
# Grab the first ROM asset of any release (latest, then all), by extension.
dl() {
  url=""
  for api in "releases/latest" "releases?per_page=30"; do
    json=$(wget -qO- --timeout=25 "https://api.github.com/repos/$1/$api" 2>/dev/null)
    [ -n "$json" ] || continue
    for e in $2; do
      url=$(printf '%s\n' "$json" | grep -o '"browser_download_url": *"[^"]*"' \
            | sed 's/.*"\(https[^"]*\)"/\1/' | grep -i "\.$e$" | head -1)
      [ -n "$url" ] && break
    done
    [ -n "$url" ] && break
  done
  if [ -n "$url" ]; then
    f="$D/$(basename "$url")"
    if wget -q --timeout=120 -O "$f" "$url" && [ -s "$f" ]; then
      chmod 644 "$f"; echo "  + $(basename "$url")"; return 0; fi
    rm -f "$f"
  fi
  echo "  - $1 (no ROM asset)"; return 1
}
echo "Fetching open-source games from GitHub into $D ..."
dl AntonioND/ucity                   "gbc gb"   # uCity - SimCity-like (GBC)
dl pinobatch/libbet                  "gb"       # Libbet and the Magic Floor
dl NesHacker/labyrinth-of-the-dragon "gbc gb"   # Labyrinth of the Dragon RPG
dl SimonLarsen/tobutobugirl-dx       "gbc gb"   # Tobu Tobu Girl Deluxe
dl NovaSquirrel/NovaTheSquirrel      "nes"      # Nova the Squirrel (platformer)
dl tbsp-/deadeus                     "gb"       # Deadeus (horror)
dl untoxa/BlackCastle                "gb"       # Black Castle
dl bbbbbr/plutoscorner               "gb gbc"   # Pluto's Corner
dl bbbbbr/CrystalQuest_gb            "gb gbc"   # Crystal Quest
dl pinobatch/240p-test-mini          "nes"      # 240p test suite
echo "Done. Open Games on the tablet (re-run this to update)."
EOF
sudo chmod +x /opt/n72-launcher/n72-get-games
echo "  fetching a few open-source games..."
/opt/n72-launcher/n72-get-games 2>/dev/null | sed 's/^/  /' || true

# --------------------------------------------------------------- wallpaper
# Prefer a landscape photo (a mountain/scene) over the square pmOS logo, which
# crops badly to 1280x800. Force a specific file with N72_WP=/path sh install...
echo "Wallpaper:"
WDIRS="/usr/share/backgrounds/gnome /usr/share/wallpapers/gnome /usr/share/backgrounds/sway /usr/share/backgrounds"
WP="$N72_WP"
[ -f "$WP" ] || WP=$(find $WDIRS 2>/dev/null -type f \( -iname '*.jpg' -o -iname '*.jpeg' -o -iname '*.png' \) \
     | grep -iE 'mountain|valley|lake|forest|hill|wood|green|morning|field|canyon|desert|beach' \
     | grep -viE 'logo|postmarket|pmos' | head -1)
[ -f "$WP" ] || WP=$(find $WDIRS 2>/dev/null -type f \( -iname '*.jpg' -o -iname '*.jpeg' \) \
     | grep -viE 'logo|postmarket|pmos|dark' | head -1)
[ -f "$WP" ] || WP=$(gsettings get org.gnome.desktop.background picture-uri 2>/dev/null \
     | sed "s/^'//;s/'$//;s#^file://##")
if [ -f "$WP" ]; then
  /opt/n72-launcher/n72-ui --wallpaper "$WP" both && echo "  set from: $WP"
else
  echo "  no wallpaper image found; home keeps its dark background"
fi
# Put a few landscape wallpapers in /root/Pictures so Settings > Wallpaper lists them.
sudo mkdir -p /root/Pictures
for f in $(find $WDIRS 2>/dev/null -type f \( -iname '*.jpg' -o -iname '*.png' \) \
           | grep -viE 'logo|postmarket|pmos|dark' | head -8); do
  sudo cp -n "$f" /root/Pictures/ 2>/dev/null || true
done
sudo chmod 755 /root /root/Pictures 2>/dev/null || true
sudo chmod 644 /root/Pictures/* 2>/dev/null || true
echo "  $(ls /root/Pictures 2>/dev/null | wc -l) wallpapers in Settings > Wallpaper"

# ----------------------------------------------------- sway host + session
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
sudo rm -f /usr/share/wayland-sessions/n72-poc.desktop

echo "--- missing libraries (empty = good) ---"
ldd /opt/n72-launcher/n72-ui 2>&1 | grep -i "not found" || true
echo "Installed. Reboot, pick 'n72' at the login screen."
