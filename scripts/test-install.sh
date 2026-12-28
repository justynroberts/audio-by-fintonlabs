#!/bin/bash
# Installs and updates into a throwaway folder. Never touches the real plug-in folders.
#   test-install.sh <app program> <older signed feed> <newer signed feed>   (feeds differ in Sawhenge's version)
set -u
A=$1 OLD=$2 NEW=$3; W=$(mktemp -d); trap '/bin/rm -rf "$W"' EXIT; bad=0
ok() { if [ "$2" = "$3" ]; then echo "ok    $1"; else echo "FAIL  $1: got '$2', wanted '$3'"; bad=1; fi; }
app() { local r=$1; shift; "$A" --root "$W/$r" --ignore-hosts "$@" 2>&1; }
ver() { defaults read "$W/$1/Contents/Info.plist" CFBundleShortVersionString 2>/dev/null || echo none; }
P=Plug-Ins/VST3

app a --feed "$OLD" --install tenet,sawhenge,lothlorien >/dev/null
ok "installs what was asked" "$(ls "$W/a/$P" | xargs)" "Lothlorien.vst3 Sawhenge.vst3 Tenet.vst3"
ok "audio units and clap too" "$(find "$W/a/Plug-Ins/Components" "$W/a/Plug-Ins/CLAP" -mindepth 1 -maxdepth 1 | wc -l | xargs)" "3"
for b in "$W/a/$P"/*.vst3; do codesign --verify --strict --deep "$b" 2>/dev/null && xcrun stapler validate -q "$b"; ok "$(basename "$b") is still signed and notarised" $? 0; done
s1=$(ver "a/$P/Sawhenge.vst3"); app a --feed "$NEW" --update; ok "background update succeeds" $? 0; s2=$(ver "a/$P/Sawhenge.vst3")
[ "$s1" != "$s2" ]; ok "background update moves Sawhenge on ($s1 to $s2)" $? 0
ok "background update adds nothing new" "$(ls "$W/a/$P" | xargs)" "Lothlorien.vst3 Sawhenge.vst3 Tenet.vst3"
ok "nothing half-finished is left" "$(ls -A "$W/a/$P" | grep -c '^\.')" "0"
app a --feed "$OLD" --install sawhenge | grep -q "older than one already seen"; ok "refuses an older list" $? 0
ok "and leaves Sawhenge alone" "$(ver "a/$P/Sawhenge.vst3")" "$s2"

cp -R "$NEW" "$W/f1"; sed -i '' 's/"version": "/"version": "9/' "$W/f1/updates.json"
app b --feed "$W/f1" --install tenet | grep -q "security check"; ok "refuses an edited list" $? 0
cp -R "$NEW" "$W/f2"; z=$(ls "$W"/f2/Tenet-*-mac.zip); printf 'X' | dd of="$z" bs=1 seek=5000 conv=notrunc 2>/dev/null
app b --feed "$W/f2" --install tenet | grep -q "did not arrive intact"; ok "refuses a changed download" $? 0
cp -R "$NEW" "$W/f3"; rm -f "$W/f3/updates.json.sig2"; app b --feed "$W/f3" --install tenet | grep -q "Could not reach"; ok "refuses an unsigned list" $? 0
cp -R "$NEW" "$W/f4"; printf '%0128d' 0 > "$W/f4/updates.json.sig2"; app b --feed "$W/f4" --install tenet | grep -q "security check"; ok "refuses a made-up signature" $? 0
ok "nothing was installed by any of those" "$(find "$W/b" -name '*.vst3' 2>/dev/null | wc -l | xargs)" "0"

mkdir -p "$W/c/Fintonlabs"; app c --feed "$OLD" --install sawhenge >/dev/null; echo '{"autoUpdate": false, "serial": 1}' > "$W/c/Fintonlabs/installer.json"
app c --feed "$NEW" --update; ok "does nothing when switched off" "$(ver "c/$P/Sawhenge.vst3")" "$s1"
app a --feed "$NEW" --list | grep -q 'struay .*installed -'; ok "list shows what is missing" $? 0

# the real scheduled job, pointed at the throwaway folder: launchd starts it, and it updates Sawhenge by itself
app d --feed "$OLD" --install sawhenge >/dev/null; app d --feed "$NEW" --enable; ok "schedules the automatic check" $? 0
plutil -lint -s "$W/d/Library/LaunchAgents/com.fintonlabs.audio-updater-test.plist"; ok "with a valid job file" $? 0
for _ in $(seq 40); do grep -q "Sawhenge updated" "$W/d/Fintonlabs/updates.log" 2>/dev/null && break; sleep 0.5; done
ok "macOS runs it and Sawhenge moves on" "$(ver "d/$P/Sawhenge.vst3")" "$s2"
if grep -q '"file": "Audio-by' "$NEW/updates.json"; then for _ in $(seq 40); do grep -q "This app updated" "$W/d/Fintonlabs/updates.log" && break; sleep 0.5; done
  grep -q "This app updated" "$W/d/Fintonlabs/updates.log"; ok "and the app updates itself" $? 0; codesign --verify --strict --deep "$W/d/Applications/Audio by Fintonlabs.app"; ok "with its signature intact" $? 0; fi
app d --disable; launchctl print "gui/$(id -u)/com.fintonlabs.audio-updater-test" >/dev/null 2>&1; [ $? != 0 ]; ok "and can be switched off again" $? 0
[ $bad = 0 ] && echo "all installer tests passed"; exit $bad
