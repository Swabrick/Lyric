#!/bin/bash
# Sandbox-only: starts the harness as an MPRIS service on a private D-Bus session
# and drives it with busctl, the way a desktop media widget or playerctl would.
# usage: dbus-run-session -- bash mpris_check.sh /path/to/harness
HARNESS=${1:-/tmp/ui_ctl/lyric}
S=org.mpris.MediaPlayer2.lyric; O=/org/mpris/MediaPlayer2; P=org.mpris.MediaPlayer2.Player
ok=0; bad=0
check() { if [ "$2" == "$3" ]; then ok=$((ok+1)); echo "ok   $1"; else bad=$((bad+1)); echo "FAIL $1: expected [$3] got [$2]"; fi; }
get() { busctl --user get-property $S $O $1 $2 2>&1; }
QT_QPA_PLATFORM=offscreen MPRIS_SERVE=14 LD_PRELOAD=/tmp/coarse.so stdbuf -o0 "$HARNESS" > /tmp/mpris_serve.log 2>&1 &
SERVE=$!
for i in $(seq 1 40); do busctl --user list 2>/dev/null | grep -q "$S" && break; sleep 0.25; done
busctl --user list | grep -q "$S" && check "service registered" yes yes || check "service registered" no yes
check "Identity" "$(get org.mpris.MediaPlayer2 Identity)" 's "Lyric"'
check "CanQuit" "$(get org.mpris.MediaPlayer2 CanQuit)" 'b false'
sleep 2
check "PlaybackStatus (playing)" "$(get $P PlaybackStatus)" 's "Playing"'
md=$(get $P Metadata); echo "$md" | grep -q 'xesam:title" s "Song 0"' && check "Metadata title" ok ok || check "Metadata title" "$md" 'contains Song 0'
echo "$md" | grep -q 'mpris:length" x 6[0-9]*' && check "Metadata length ~60 s" ok ok || check "Metadata length" "$md" 'x 60000000'
echo "$md" | grep -q 'xesam:artist" as 1 "Artist 0"' && check "Metadata artist" ok ok || check "Metadata artist" "$md" 'Artist 0'
echo "$md" | grep -q 'mpris:artUrl' && echo "note: art url present" || echo "note: no art url (test tracks have no cover)"
check "CanGoNext" "$(get $P CanGoNext)" 'b true'
pos=$(get $P Position | awk '{print $2}'); [ "${pos:-0}" -gt 500000 ] && check "Position advancing" ok ok || check "Position advancing" "$pos" '>500000'
busctl --user call $S $O $P Pause >/dev/null; sleep 1
check "Pause" "$(get $P PlaybackStatus)" 's "Paused"'
busctl --user call $S $O $P PlayPause >/dev/null; sleep 1
check "PlayPause" "$(get $P PlaybackStatus)" 's "Playing"'
busctl --user call $S $O $P Next >/dev/null; sleep 2
get $P Metadata | grep -q 'xesam:title" s "Song 1"' && check "Next -> Song 1" ok ok || check "Next -> Song 1" "$(get $P Metadata)" 'Song 1'
tid=$(get $P Metadata | grep -o '"mpris:trackid" o "[^"]*"' | sed 's/.* o "\(.*\)"/\1/')
busctl --user call $S $O $P SetPosition ox "$tid" 20000000 >/dev/null; sleep 1
pos=$(get $P Position | awk '{print $2}'); [ "${pos:-0}" -ge 19000000 ] && check "SetPosition 20 s" ok ok || check "SetPosition 20 s" "$pos" '>=19000000'
busctl --user call $S $O $P SetPosition ox "/org/lyric/track/999" 1000000 >/dev/null; sleep 0.5
pos2=$(get $P Position | awk '{print $2}'); [ "${pos2:-0}" -ge 19000000 ] && check "SetPosition for a stale track is ignored" ok ok || check "stale SetPosition ignored" "$pos2" '>=19000000'
busctl --user set-property $S $O $P Volume d 0.4 >/dev/null; sleep 1
v=$(get $P Volume | awk '{print $2}'); [ "$v" == "0.4" ] && check "Volume set" ok ok || check "Volume set" "$v" 0.4
busctl --user call $S $O $P Seek x 5000000 >/dev/null; sleep 1
pos3=$(get $P Position | awk '{print $2}'); [ "${pos3:-0}" -ge 24000000 ] && check "Seek +5 s" ok ok || check "Seek +5 s" "$pos3" '>=24000000'
wait $SERVE
echo "--- $ok passed, $bad failed"; head -2 /tmp/mpris_serve.log
[ $bad -eq 0 ]
