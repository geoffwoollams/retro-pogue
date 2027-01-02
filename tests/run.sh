#!/bin/bash
# Tests dist/retro-pogue with small games of its own (tests/games.py): no real games, no window, no sound, no graphics card. About a minute.
# usage: tests/run.sh    SLOWER=N gives everything N times as long. What it made stays in build/tests/ to look at, or in build/NAME/
# with WORK=NAME: two at once need a name each.
cd "$(dirname "$0")/.." || exit 1
# a network of its own, where nobody else is found, and no graphics card, whatever a driver tries
if [ -z "$RETRO_TEST_ALONE" ] && unshare --map-current-user --keep-caps -mn true 2> /dev/null; then
    RETRO_TEST_ALONE=1 exec unshare --map-current-user --keep-caps -mn bash -c 'ip link set lo up
    [ ! -d /dev/dri ] || mount -t tmpfs none /dev/dri || exit 1
    for each in /dev/nvidia*; do [ ! -c "$each" ] || mount --bind /dev/null "$each" || exit 1; done
    exec "$0" "$@"' tests/run.sh "$@"
fi
work=$PWD/build/${WORK:-tests} program=${RETRO_POGUE:-$PWD/dist/retro-pogue} slower=${SLOWER:-1}
core=${CORE_TEST:-$PWD/build/release/core-test}
rm -rf "$work"; mkdir -p "$work/games"
# no way to the real desktop, its D-Bus or its speakers, whatever a driver tries
export XDG_RUNTIME_DIR=$work/run; mkdir -m 700 "$XDG_RUNTIME_DIR"
export WAYLAND_DISPLAY=/nonexistent DBUS_SESSION_BUS_ADDRESS=unix:path=/nonexistent PIPEWIRE_REMOTE=none PULSE_SERVER=unix:/nonexistent ALSA_CONFIG_PATH=/nonexistent
unset DISPLAY XAUTHORITY
# nor to a real controller: only the scripts' own
export SDL_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT=0xffff/0xffff
# nor to a real graphics card: Mesa draws on the processor
mkdir "$work/no-cards"; export RETRO_POGUE_PCI=$work/no-cards LIBGL_ALWAYS_SOFTWARE=1 LP_NUM_THREADS=2
export __GLX_VENDOR_LIBRARY_NAME=mesa __EGL_VENDOR_LIBRARY_FILENAMES=$(ls /usr/share/glvnd/egl_vendor.d/*mesa.json 2> /dev/null | head -1)
[ -n "$VK_DRIVER_FILES" ] || VK_DRIVER_FILES=$(ls /usr/share/vulkan/icd.d/lvp_icd*.json 2> /dev/null | head -1)
export VK_DRIVER_FILES
python3 tests/games.py "$work/games"
printf 'Zero' > "$work/games/odd/short.nes"
before=$(cd "$work/games" && find . | sort | xargs -d '\n' stat -c '%n %s %Y' | sha256sum)
ok() { passed=$((passed + 1)); }
bad() { failed=$((failed + 1)); echo "FAILED: $1"; }
is() { [ "$2" = "$3" ] && ok || bad "$1 is $2, not $3"; } # WHAT IS SHOULD-BE
# a value in JSON: json FILE EXPRESSION
json() { python3 -I -c 'import json, sys
d = json.load(open(sys.argv[1]))
print(eval(sys.argv[2]))' "$1" "$2" 2>&1 | tail -1; }
info() { # PATH EXPRESSION EXPECTED
    timeout $((30 * slower)) "$program" info "$work/games/$1" > "$work/info.json" 2> /dev/null
    is "info $1: $2" "$(json "$work/info.json" "$2")" "$3"
}
"$program" update now 2> /dev/null; is "update takes nothing else" $? 2
mkdir -p "$work/pogue/a/runtime"; cp "$program" "$work/pogue/a/runtime/retro-pogue"
is "update of Pogue's own copy" "$("$work/pogue/a/runtime/retro-pogue" update 2>&1; echo $?)" "retro-pogue: this one belongs to Pogue, which updates it
1"
# play NAME PATH EXPECTED-STATUS [OPTION...] < SCRIPT, whose @ is the test's own folder
play() {
    local name=$1 path=$2 status=$3; shift 3
    local dir=$work/$name; mkdir -p "$dir"; sed "s#@#$dir/#g" > "$dir/script"
    env SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy HOME="$dir" RETRO_POGUE_DATA="${DATA:-$dir/data}" \
        RETRO_POGUE_SCRIPT="$dir/script" timeout -k 5 $((200 * slower)) "$program" launch "$path" --windowed "$@" > "$dir/out" 2> "$dir/err"
    local got=$?
    [ $got = "$status" ] && ok || bad "$name: exit status $got, not $status: $(head -3 "$dir/err") $(head -c 300 "$dir/out")"
}
code() { is "$1: code" "$(json "$work/$1/out" 'd["error"]["code"]')" "$2"; }
shows() { is "$1" "$(python3 -I tests/look.py "$work/$1.png")" "$2"; } # NAME/PICTURE COLOUR
log() { grep -q "$2" "$work/$1/data/log.txt" && ok || bad "$1: no \"$2\" in log.txt"; }
without() { grep -q "$2" "$work/$1/data/log.txt" && bad "$1: \"$2\" in log.txt" || ok; }
# the byte the games keep, in the file of one's save
kept() { od -An -tx1 -N1 "$work/$1"/data/saves/*/game.sav 2> /dev/null | tr -d ' '; }
nes="$work/games/Test Game (Europe).nes" gb="$work/games/Test Game (Europe).gb"
part() { passed=0 failed=0; "$1"; echo "$passed $failed" > "$work/$1.count"; }

part_info() {
    local wrong; wrong=$(python3 -I tests/words.py) && ok || bad "its own words: $wrong"
    info "Test Game (Europe).gb" 'd[0]["name"], d[0]["system"], d[0]["region"], len(d)' "('Test Game', 'gb', 'Europe', 1)"
    info "Test Game (USA).gbc" 'd[0]["name"], d[0]["system"], d[0]["region"]' "('Test Game', 'gbc', 'America')"
    local each
    for each in gba:gba nes:nes sfc:snes sms:mastersystem md:megadrive z64:n64; do info "Test Game (Europe).${each%:*}" 'd[0]["name"], d[0]["system"], d[0]["needs"]' "('Test Game', '${each#*:}', '')"; done
    info "Packed Game (Europe).zip" 'd[0]["name"], d[0]["system"]' "('Packed Game', 'nes')"
    info "Other Game (Europe).7z" 'd[0]["name"], d[0]["system"]' "('Other Game', 'nes')"
    # the same game, however it was copied
    local id; for each in "sfc odd/copied.smc" "z64 odd/swapped.v64" "z64 odd/little.n64" "nes Packed_Game_(Europe).zip"; do
        "$program" info "$work/games/Test Game (Europe).${each%% *}" > "$work/info.json"; id=$(json "$work/info.json" 'd[0]["id"]')
        each=${each#* }; info "${each//_/ }" 'd[0]["id"]' "$id"
    done
    # contents, not names, say what it is
    cp "$nes" "$work/wrong-name.gb"; "$program" info "$work/wrong-name.gb" > "$work/info.json"; is "a wrong name" "$(json "$work/info.json" 'd[0]["system"]')" nes
    info . 'sorted({x["system"] for x in d})' "['gb', 'gba', 'gbc', 'mastersystem', 'megadrive', 'n64', 'nes', 'snes']"
    for each in empty.gb:damaged short.nes:damaged zeros.nes:not-a-game noise.sfc:not-a-game noise.bin:not-a-game text.gba:not-a-game noise.zip:damaged nameless.7z:damaged none.zip:not-a-game two.zip:several-games nothing.nes:missing; do
        info "odd/${each%:*}" 'd["error"]["code"]' "${each#*:}"
    done
    # what is too large for a game: a disc's file isn't one, and an archive can have one beside such a file
    truncate -s 80M "$work/large.bin"
    python3 -I -c 'import sys, zipfile
with zipfile.ZipFile(sys.argv[2], "w") as pack: pack.writestr("film.mpg", bytes(80 << 20)), pack.write(sys.argv[1], "Large Game (Europe).nes")' "$nes" "$work/large.zip"
    "$program" info "$work/large.bin" > "$work/info.json"; is "a large file" "$(json "$work/info.json" 'd["error"]["code"]')" not-a-game
    "$program" info "$work/large.zip" > "$work/info.json"; is "a large archive" "$(json "$work/info.json" 'd[0]["name"], d[0]["system"]')" "('Large Game', 'nes')"
    rm "$work"/large.*
    mkdir "$work/nothing"; "$program" info "$work/nothing" > "$work/info.json"; is "a folder without games" "$? $(cat "$work/info.json")" "0 []"
    # known before the game was ever started
    "$program" saves "$nes" > "$work/saves.json"; id=$("$program" info "$nes" | python3 -c 'import json, sys; print(json.load(sys.stdin)[0]["id"])')
    is saves "$(json "$work/saves.json" 'd["saves"], d["shared"]')" "(['saves/$id/game.sav'], False)"
    "$program" settings > "$work/settings.json"; is settings "$(json "$work/settings.json" 'all("default" in x for x in d)')" True
    is "the Nintendo 64's cache" "$(json "$work/settings.json" '[(x["default"], x["least"], x["most"]) for x in d if x["name"] == "nintendo_64_cache"]')" \
        "[('$([ "$(uname -m)" = x86_64 ] && echo "192', 32, 512" || echo "64', 32, 64"))]"
    "$program" controllers > "$work/controllers.json"; is controllers "$(json "$work/controllers.json" 'type(d).__name__')" list
}

part_consoles() {
    local each button before after extension
    for each in gb:light:dark gbc:red:green gba:red:green nes:red:green sfc:red:green sms:red:green md:red:green z64:red:red; do
        IFS=: read -r extension before after <<< "$each"
        case $extension in sms) button=cross;; md) button=l1;; *) button=circle;; esac
        play "plays-$extension" "$(ls "$work/games/Test Game "*".$extension")" 0 --set game_boy_colors=gray --set link_cable=off <<S &
fast on
100 shot @1.png
101 save 3
110 press $button
130 shot @2.png
140 load 3
141 shot @3.png
150 press $button
220 quit
S
    done; wait
    for each in gb:light:dark gbc:red:green gba:red:green nes:red:green sfc:red:green sms:red:green md:red:green z64:red:red; do
        IFS=: read -r extension before after <<< "$each"
        shows "plays-$extension/1" $before; shows "plays-$extension/2" $after; shows "plays-$extension/3" $before
        log "plays-$extension" "^ended"; without "plays-$extension" "error"
        [ $extension = z64 ] || is "what $extension kept" "$(kept "plays-$extension")" 42
    done
    [ -z "$(ls "$work"/plays-z64/data/saves/*/)" ] && ok || bad "a save nobody made"
    # carried on: what was kept shows at once
    for extension in gba nes sfc sms md; do
        DATA=$work/plays-$extension/data play "again-$extension" "$(ls "$work/games/Test Game "*".$extension")" 0 <<< "fast on
100 shot @1.png
101 quit"
        shows "again-$extension/1" green
    done
}

part_ways() {
    play menu "$nes" 0 --title "A Game" <<'S'
fast on
60 menu
80 window @menu.png
100 press circle 2
130 key F11
160 quit
S
    [ -s "$work/menu/menu.png" ] && ok || bad "no picture of the menu"
    { echo "60 menu"; for i in {1..6}; do echo "$((80 + i * 12)) key Down"; done; echo "170 key Return"; echo "260 quit"; } | play from-menu "$nes" 0 --title "A Game"
    [ "$(find "$work/from-menu" -path "*creenshot*/A Game *.png" -size +0 | wc -l)" = 1 ] && ok || bad "no screenshot from the menu"
    # a game changes the rate of its sound, and it is played at that
    play rate "$(ls "$work/games/Test Game "*.gba)" 0 <<< "300 report
301 quit"
    is "a game's sound at another rate" "$(grep -oP "^sound: \K\d+" "$work/rate/data/log.txt" | tail -1)" 65536
    for look in smooth scanlines handheld; do
        play "look-$look" "$nes" 0 --set screen=$look --set size=fill --set show_fps=on <<< "fast on
60 shot @1.png
61 term"
        shows "look-$look/1" red; log "look-$look" "told to end"
    done
    play packed "$work/games/Packed Game (Europe).zip" 0 <<< "fast on
60 shot @1.png
61 quit"; shows packed/1 red
    play crash "$nes" 139 <<< "10 crash"; code crash crashed
    play nothing "$work/games/odd/none.zip" 1 <<< "1 quit"; code nothing not-a-game
    play missing "$work/games/odd/nothing.nes" 1 <<< "1 quit"; code missing missing
    play several "$work/games" 1 <<< "1 quit"; code several several-games
    play sizes "$work/games/odd/sizes.nes" 1 <<< "1 quit"; code sizes core-failed
    play setting "$nes" 1 --set screen=round <<< "1 quit"; code setting bad-setting
    play setting2 "$nes" 1 --set nothing=1 <<< "1 quit"; code setting2 bad-setting
    for each in 31 0 -64 64MB 9999 ""; do play cache "$nes" 1 --set "nintendo_64_cache=$each" <<< "1 quit"; code cache bad-setting; done
    for each in "$nes" "$work/games/Test Game (Europe).z64"; do play cache2 "$each" 0 --set nintendo_64_cache=32 <<< "10 quit"; without cache2 "warning memory"; done
    play player "$nes" 1 --player keyboard=9 <<< "1 quit"; code player bad-player
    play option "$nes" 2 --nonsense x <<< "1 quit"
    DATA=/proc/nothing play folder "$nes" 1 <<< "1 quit"; code folder data-folder
    VK_DRIVER_FILES=/nonexistent play vulkan "$work/games/Test Game (Europe).z64" 1 <<< "1 quit"; code vulkan no-vulkan
    mkdir -p "$work/window"
    env SDL_VIDEO_DRIVER=nonsense RETRO_POGUE_DATA="$work/window/data" timeout $((20 * slower)) "$program" launch "$nes" > "$work/window/out" 2> /dev/null; code window no-window
    # a save that can't be written (a folder is in its place) is tried again, but not all the time, and the game says so when it ends
    # (in memory, where it can: a slow disk has the game ended by force, before it can say so)
    mkdir -p "$work/full"; mount -t tmpfs none "$work/full" 2> /dev/null
    blocked full &
    play full "$nes" 1 <<< "20 until @now
21 press circle
100 fast on
2500 quit"
    code full save-not-written
    local tries; tries=$(grep -c "save can't be written" "$work/full/data/log.txt")
    [ "$tries" -ge 4 ] && [ "$tries" -le 9 ] && ok || bad "full: tried $tries times"
    # the same game twice, with the same save
    DATA=$work/twice play twice-1 "$nes" 0 <<< "150 quit" &
    for ((i = 0; i < 300 * slower; i++)); do grep -qs "^started" "$work/twice/log.txt" && break; sleep 0.1; done
    DATA=$work/twice play twice-2 "$nes" 1 <<< "1 quit"; code twice-2 already-running; wait $!
    # a game that was just ended starts again, though the disk isn't done with what it saved last
    if cc -shared -fPIC tests/slow.c -o "$work/slow.so"; then
        SLOW_UNTIL=$work/slow-now LD_PRELOAD=$work/slow.so DATA=$work/slow play slow-1 "$nes" 0 <<< "40 press circle
50 quit"
        ls "$work"/slow/saves/*/game.sav 2> /dev/null && bad "slow-1: the disk wasn't slow" || ok
        (sleep 2; touch "$work/slow-now") &
        SLOW_UNTIL=$work/slow-now LD_PRELOAD=$work/slow.so DATA=$work/slow play slow-2 "$nes" 0 <<< "60 shot @1.png
61 quit"
        shows slow-2/1 green
        grep -q "^the game was still ending" "$work/slow/log.txt" && ok || bad "slow-2 didn't wait"
        # full, and then so slow as well that the last try has no end
        blocked slow-full &
        (for ((i = 0; i < 600 * slower; i++)); do grep -qs "save can't be written" "$work/slow-full/data/log.txt" && break; sleep 0.1; done; touch "$work/slow-full/from") &
        SLOW_FROM=$work/slow-full/from SLOW_UNTIL=/nonexistent LD_PRELOAD=$work/slow.so play slow-full "$nes" 1 <<< "20 until @now
21 press circle
80 until @from
81 quit"
        code slow-full save-not-written; log slow-full "ended by force"
    else bad "tests/slow.c doesn't compile"; fi
    # files of the player's that are broken
    local id; id=$("$program" info "$nes" | python3 -c 'import json, sys; print(json.load(sys.stdin)[0]["id"])')
    mkdir -p "$work/broken/data/saves/$id" "$work/broken/data/states/$id"
    echo x > "$work/broken/data/saves/$id/game.sav"; echo x > "$work/broken/data/states/$id/slot1.state"
    head -c 200000 /dev/urandom > "$work/broken/data/states/$id/slot2.state"
    play broken "$nes" 0 <<< "fast on
50 load 1
60 load 2
70 load 3
100 shot @1.png
101 quit"
    shows broken/1 red
    # stopped for a while, as when the computer has no time for it, and then on
    play stopped "$nes" 0 <<< "300 shot @1.png
301 quit" &
    for ((i = 0; i < 300 * slower; i++)); do grep -qs "^started" "$work/stopped/data/log.txt" && break; sleep 0.1; done
    sleep 1; local pid; pid=$(for p in $(pgrep -x "${program##*/}"); do tr '\0' '\n' < "/proc/$p/environ" 2> /dev/null | grep -qx "HOME=$work/stopped" && echo "$p"; done | tail -1)
    kill -STOP "$pid"; sleep 5; kill -CONT "$pid"; wait $!; shows stopped/1 red
}

# which of these made-up graphics cards is taken: cards NAME "ADDRESS VENDOR DRIVER FIRST"... then the game's options in CARDS
cards() {
    local name=$1 each address vendor driver first; shift
    for each; do
        read -r address vendor driver first <<< "$each"
        mkdir -p "$work/pci-$name/$address/drm/renderD250"; ln -s "/drivers/$driver" "$work/pci-$name/$address/driver"
        echo 0x030000 > "$work/pci-$name/$address/class"; echo "$vendor" > "$work/pci-$name/$address/vendor"; echo "$first" > "$work/pci-$name/$address/boot_vga"
    done
    RETRO_POGUE_PCI=$work/pci-$name play "card-$name" "$nes" 0 $CARDS <<< "3 quit"
}
chosen() { is "card $1" "$(sed -n 's/^graphics card: \(.*\) chosen.*/\1/p' "$work/card-$1/data/log.txt" | head -1)" "$2"; }
part_cards() {
    local intel="0000:00:02.0 0x8086 i915 1" nvidia="0000:01:00.0 0x10de nvidia 0"
    unset DRI_PRIME __NV_PRIME_RENDER_OFFLOAD __GLX_VENDOR_LIBRARY_NAME __EGL_VENDOR_LIBRARY_FILENAMES
    CARDS= cards auto "$intel" "$nvidia"; chosen auto 0000:00:02.0
    CARDS="--set graphics_card=fast" cards fast "$intel" "$nvidia"; chosen fast 0000:01:00.0
    CARDS= cards one "$intel"; chosen one ""
    DRI_PRIME=1 CARDS= cards told "$intel" "$nvidia"; chosen told ""; log card-told "left to DRI_PRIME=1"
}

# A folder is where NAME's save would be, once it runs. Then there is a file `now`
blocked() {
    local each; for ((i = 0; i < 300 * slower; i++)); do grep -qs "^started" "$work/$1/data/log.txt" && break; sleep 0.1; done
    for each in "$work/$1"/data/saves/*/; do mkdir -p "$each/game.sav/x"; done; touch "$work/$1/now"
}

# The main thread gets stuck, and the game is told to end: it has to be gone in MOST milliseconds, counted from the signal, or
# from the "hang" in the log where the script does what the player does.
# stuck NAME MOST term|script [EXIT-STATUS] < SCRIPT
stuck() {
    local name=$1 most=$2 how=$3 want=${4:-0} dir=$work/$1; mkdir -p "$dir"; cat > "$dir/script"
    env SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy HOME="$dir" RETRO_POGUE_DATA="$dir/data" \
        RETRO_POGUE_SCRIPT="$dir/script" "$program" launch "$nes" --windowed > "$dir/out" 2> "$dir/err" &
    local pid=$! start took got state
    for ((i = 0; i < 600 * slower; i++)); do grep -qs "^hang" "$dir/data/log.txt" && break; sleep 0.05; done
    if [ "$how" = term ]; then sleep 0.5; start=${EPOCHREALTIME/./}; kill -TERM $pid; else start=${EPOCHREALTIME/./}; fi
    # Until its main thread is gone: the graphics driver's own threads have the lowest priority, and take seconds to go on a busy computer
    while state=$(sed 's/.*) //' /proc/$pid/stat 2> /dev/null) && [[ $state != [ZX]* ]]; do
        [ $(((${EPOCHREALTIME/./} - start) / 1000)) -lt $((30000 * slower)) ] || kill -9 $pid; sleep 0.02
    done
    took=$(((${EPOCHREALTIME/./} - start) / 1000)); wait $pid; got=$?
    echo "$name: gone after $took ms" >> "$work/times"
    [ "$got" = "$want" ] && [ $took -lt $((most * slower)) ] && ok || bad "$name: exit status $got after $took ms"
}
part_stuck() {
    stuck healthy 3000 term <<< "40 press circle
150 hang picture 1"; is "healthy: what was kept" "$(kept healthy)" 42; without healthy "error"
    stuck frame 3000 term <<< "40 press circle
150 hang frame"; is "frame: what was kept" "$(kept frame)" 42; log frame "ended by force"
    # in the middle of the game's saving
    stuck saving 3000 term <<< "40 press circle
45 hang frame"; is "saving: what was kept" "$(kept saving)" ""
    stuck picture 3000 term <<< "50 hang picture"
    stuck sound 3000 term <<< "50 hang sound"
    stuck ending 3000 script <<< "50 hang end
51 quit"
    # the disk doesn't answer the thread that writes the save
    stuck disk 3500 term <<< "40 hang disk
50 press circle"
    # nor can the save be written in its place: a folder is there
    blocked stuck-full & stuck stuck-full 3500 term 1 <<< "20 until $work/stuck-full/now
40 hang disk
50 press circle"; code stuck-full save-not-written
    stuck close 4500 script <<< "50 later 1 close
50 hang frame"
    stuck button 4500 script <<< "50 later 1 button
50 hang frame"
    stuck keys 13500 script <<< "50 later 1 keys
50 hang frame"
}

# Several copies share the controllers: three of one model and the keyboard, all used at the same time
model=ff00c23affff0000ffff000000007601
share() { # NAME WHAT-IS-HELD [OPTION...]
    local name=$1 want=$2; shift 2
    play "$name" "$nes" 0 "$@" <<'S'
pads 3 alike
20 hold 1:cross
20 hold 2:circle
20 hold 3:square
26 held
27 release 1:cross
27 release 2:circle
27 release 3:square
30 shake 1
40 unplug 1
50 plug 1
60 hold 1:cross
66 held
67 release 1:cross
70 unplug 2
80 hold 1:cross
86 held
87 release 1:cross
90 plug 2
100 hold 2:circle
106 held
110 quit
S
    is "$name: held" "$(sed -n 's/^held: \([0-9a-f]*\) \([0-9a-f]*\), .*/\1-\2/p' "$work/$name/data/log.txt" | tr '\n' ' ')" "$want "
}
part_controllers() {
    share all "7-0 1-0 1-0 2-0"
    share first "1-0 1-0 1-0 0-0" --only-players --player $model=1
    share next "2-0 0-0 0-0 2-0" --only-players --player "$model#2=1"
    share nobody "0-0 0-0 0-0 0-0" --only-players
}

# In a window of another program, on an X11 display that nobody sees
part_window() {
    if ! command -v xvfb-run > /dev/null; then echo "no xvfb-run here: a part of a screen isn't tested"; return; fi
    mkdir "$work/part"
    env SDL_VIDEO_DRIVER=x11 xvfb-run -a -s "-screen 0 1920x1080x24" python3 -I tests/part.py "$program" "$nes" "$work/part" "$slower" > "$work/part/said" 2>&1
    grep -v '^[0-9]* [0-9]*$' "$work/part/said"
    read -r passed failed <<< "$(tail -n 1 "$work/part/said")"
    [[ $passed$failed =~ ^[0-9]+$ ]] || passed=0 failed=1
    # the window's first event read by another thread before libdecor looks for it
    if ! command -v gamescope cc > /dev/null; then echo "no gamescope or cc here: a late event isn't tested"; return; fi
    local dir=$work/late; mkdir -p "$dir"; cc -shared -fPIC tests/late.c -o "$dir/late.so" -ldl || { bad "tests/late.c doesn't compile"; return; }
    echo "60 quit" > "$dir/script"
    env LATE_FILE="$dir/late" SDL_AUDIO_DRIVER=dummy HOME="$dir" RETRO_POGUE_DATA="$dir/data" RETRO_POGUE_SCRIPT="$dir/script" timeout -k 5 $((200 * slower)) \
        tests/hidden-desktop.sh wayland env LD_PRELOAD="$dir/late.so" "$program" launch "$nes" --windowed > "$dir/out" 2>&1
    is "late: exit status" "$?" 0; [ -s "$dir/late" ] && ok || bad "nothing was late"; log late "^ended"
}

# The consoles without a window: two copies from one state stay the same to the last byte, also when one goes through its state all the time
part_cores() {
    [ -x "$core" ] || { echo "no core-test here: the consoles aren't compared"; return; }
    local extension how
    for extension in gb gbc gba nes sfc sms md z64; do
        for how in "" "--state-every 7"; do
            timeout $((200 * slower)) "$core" $how "$(ls "$work/games/Test Game "*".$extension")" run 50 hold 1 south run 7 twin run 60 hold 1 east run 60 > "$work/core-$extension" 2>&1 && ok || bad "core $extension $how: $(tail -2 "$work/core-$extension")"
        done
    done
    # both start alike, whenever that is
    [ "$("$core" "$work/games/Test Game (Europe).sms" run 60 hash | grep ^frame)" = "$("$core" "$work/games/Test Game (Europe).sms" run 60 hash | grep ^frame)" ] && ok || bad "two consoles start differently"
    # each has a tone, as loud on both sides
    for each in gb gba nes sms md; do
        read -r left right <<< "$("$core" "$(ls "$work/games/Test Game "*".$each")" run 60 hash | grep -oP "loudest \K.*")"
        [ "$left" -gt 500 ] && [ "$left" = "$right" ] && ok || bad "$each sounds as loud as $left left and $right right"
    done
    # nor does a damaged header end it
    for each in gb gba nes sfc sms md; do
        [[ $("$core" "$(ls "$work/games/Test Game "*".$each")" heads 60 1 2> /dev/null) =~ [1-9][0-9]?\ of\ 60\ started,\ 0\ ended ]] && ok || bad "a damaged header ends $each"
    done
    # a console's state may come from another computer: a damaged one ends nothing
    for each in gb gba nes sfc sms md; do
        [[ $("$core" "$(ls "$work/games/Test Game "*".$each")" run 60 damage 60 1 2> /dev/null) == *", 0 ended it"* ]] && ok || bad "a damaged state ends $each"
    done
}

# What is compiled of a Nintendo 64 game has more or less room, and none of that shows in what the console does
part_room() {
    [ -x "$core" ] || { echo "no core-test here: the room isn't tested"; return; }
    local game="$work/games/Long Game (Europe).z64" each most=64 dir=$work/room small large
    [ "$(uname -m)" = x86_64 ] && most=512
    mkdir -p "$dir"
    room() { # NAME [OPTION...]: a long run, its pictures and sound and state, how often it was full, and the most memory it had
        local name=$1; shift
        python3 -I -c 'import resource, subprocess, sys
done = subprocess.run(sys.argv[2:], stdout=open(sys.argv[1], "w"), stderr=subprocess.STDOUT).returncode
print("memory", resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss // 1024, file=open(sys.argv[1], "a"))
sys.exit(done != 0)' "$dir/$name" timeout $((200 * slower)) "$core" "$@" "$game" run 60 hash run 10 hash
    }
    full() { grep -c "flushing" "$dir/$1"; }
    for each in 32 64 192 512; do
        [ $each -le $most ] || continue
        room $each --code-room $each && ok || bad "room $each: $(tail -3 "$dir/$each")"
        is "room $each: what the console does" "$(grep ^frame "$dir/$each")" "$(grep ^frame "$dir/32")"
    done
    [ "$(grep -c ^frame "$dir/32")" = 2 ] && [ "$(full 32)" -gt "$(full 64)" ] && [ "$(full 64)" -gt 0 ] && ok || bad "full $(full 32) times with 32 MB, $(full 64) with 64"
    small=$(grep -oP "^memory \K.*" "$dir/32") large=$(grep -oP "^memory \K.*" "$dir/$([ $most = 64 ] && echo 64 || echo 192)")
    [ "$small" -lt "$large" ] && ok || bad "$small MB in all with the smallest, $large with the default"
    # two copies from one state
    timeout $((200 * slower)) "$core" --code-room 32 "$game" run 60 twin run 5 > "$dir/twin" 2>&1 && ok || bad "room twin: $(tail -2 "$dir/twin")"
    # as much memory as that can't be had
    command -v cc > /dev/null || { echo "no cc here: a lack of memory isn't tested"; return; }
    cc -shared -fPIC tests/room.c -o "$dir/room.so" -ldl || { bad "tests/room.c doesn't compile"; return; }
    if [ $most = 512 ]; then
        is "with memory" "$(grep -c "warning memory" "$dir/192")" 0
        ROOM=100 LD_PRELOAD="$dir/room.so" timeout $((200 * slower)) "$core" --code-room 192 "$game" run 60 hash run 10 hash > "$dir/less" 2>&1 && ok || bad "room less: $(tail -2 "$dir/less")"
        is "with less than it wanted, what the console does" "$(grep ^frame "$dir/less")" "$(grep ^frame "$dir/32")"
        grep -q "warning memory: 64 MB.*, not 192" "$dir/less" && [ "$(full less)" = "$(full 64)" ] && ok || bad "room less: $(grep -v ^CPU "$dir/less")"
    fi
    echo "10 quit" > "$dir/script"
    ROOM=8 LD_PRELOAD="$dir/room.so" SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy HOME="$dir" RETRO_POGUE_DATA="$dir/data" RETRO_POGUE_SCRIPT="$dir/script" \
        timeout $((200 * slower)) "$program" launch "$game" --windowed > "$dir/out" 2> "$dir/err"
    is "without memory: exit status" $? 1; code room core-failed
}

# Two computers are two network namespaces. one NAME GAME [OPTION...] < SCRIPT
one() {
    local dir=$work/$1 path=$2; shift 2; mkdir -p "$dir"; sed "s#@#$dir/#g" > "$dir/script"
    env SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy HOME="$dir" RETRO_POGUE_DATA="$dir/data" RETRO_POGUE_SCRIPT="$dir/script" \
        timeout --foreground -k 5 $((200 * slower)) "$program" launch "$path" --windowed "$@" > "$dir/out" 2> "$dir/err"
    echo $? > "$dir/status"
}
cable() { # COMMANDS here, then with `there` on the other computer
    unshare --map-current-user --keep-caps -mn bash -c '
    ip link set lo up
    unshare -n sleep '$((450 * slower))' & other=$!
    while [ "$(readlink /proc/$other/ns/net)" = "$(readlink /proc/self/ns/net)" ]; do sleep 0.02; done
    ip link add here type veth peer name there netns $other; ip addr add 10.9.0.1/${BITS:-24} brd + dev here; ip link set here up
    nsenter -t $other -n bash -c "ip link set lo up; ip addr add 10.9.0.2/${BITS:-24} brd + dev there; ip link set there up"
    [ -z "$BITS" ] || { ip route add 10.9.0.2 dev here; nsenter -t $other -n ip route add 10.9.0.1 dev there; }
    there() { nsenter -t $other -n bash -c "$*"; }
    '"$1"'; kill $other' 2> /dev/null
}
one_by_one() { [ "$slower" = 1 ] || wait; } # an emulated processor has no time for all of them
linked() { log "$1" "together: begins, \|together: begins after"; }
ended() { is "$1: exit status" "$(cat "$work/$1/status" 2> /dev/null)" "$2"; }
part_together() {
    if ! unshare --map-current-user --keep-caps -mn true 2> /dev/null; then echo "no network namespaces here: playing together isn't tested"; return; fi
    export -f one; export work program slower nes gb model LAN_TEST_TAILSCALE=/nonexistent RETRO_POGUE_SLOWER=$((slower > 12 ? 12 : slower))
    export meets='3 linked
60 shot @1.png' shared="--set play_together=on" extension name
    # (when the one that leads leaves, a guest has its own game again: nobody leaves before the other's picture is there)
    # what one presses is seen on both: a game with a cable, and one console with two controllers
    cable 'one gb-1 "$gb" --set game_boy_colors=gray <<< "1 save 2
$meets
100 press circle
160 shot @2.png
170 save 1
180 load 1
300 alone
301 save 3
302 load 2
330 shot @3.png
331 load 1
340 shot @4.png
341 quit" & a=$!
    there "one gb-2 \"\$gb\" --set game_boy_colors=gray <<< \"\$meets
160 shot @2.png
170 menu
230 press circle 2
250 term\""; wait $a' &
    one_by_one
    # two games that aren't the same: each is beside the other
    cable 'one mixed-1 "$gb" --set game_boy_colors=gray <<< "$meets
160 shot @2.png
161 until $work/mixed-2/2.png
161 quit" & a=$!
    there "one mixed-2 \"\$work/games/Test Game (USA).gbc\" <<< \"\$meets
100 press circle
160 shot @2.png
161 until $work/mixed-1/2.png
161 quit\""; wait $a' &
    one_by_one
    # and one that was there when the first one called, whose game isn't, but no longer when it is needed
    mkdir "$work/shelf"; cp "$gb" "$work/games/Test Game (USA).gbc" "$work/shelf/"; cp "$work/games/Test Game (USA).gbc" "$work/another.gbc"; echo >> "$work/another.gbc"
    cable 'one gone-1 "$work/shelf/Test Game (Europe).gb" <<< "1 until $work/gone-3/status
2 quit" & a=$!
    there "one gone-2 \"\$work/another.gbc\" <<< \"500 quit\""; rm "$work/shelf/Test Game (USA).gbc"
    there "one gone-3 \"\$work/games/Test Game (USA).gbc\" <<< \"500 quit\""; wait $a' &
    one_by_one
    # the others leave one after the other, and it goes on with the next. (Which of two leads is up to chance)
    cable 'one again-1 "$gb" --set game_boy_colors=gray <<< "1 linked
2 alone
3 linked
4 alone
5 linked
60 shot @1.png
100 press circle
160 shot @2.png
161 until $work/again-4/2.png
161 quit" & a=$!
    for n in 2 3; do there "one again-$n \"\$gb\" <<< \"3 linked
60 quit\""; done
    there "one again-4 \"\$gb\" --set game_boy_colors=gray <<< \"3 linked
60 shot @1.png
160 shot @2.png
161 until $work/again-1/2.png
161 quit\""; wait $a' &
    one_by_one
    # a third one comes, and the disk of the one that follows is ten seconds late with its game: they wait, and it still answers
    if cc -shared -fPIC tests/slow.c -o "$work/late.so"; then
        cable 'for n in 1 2; do SLOW_GAME=/trio/3.gba SLOW_FROM=$work/trio-$n/from SLOW_UNTIL=$work/trio-$n/until LD_PRELOAD=$work/late.so \
            one trio-$n "$work/games/odd/trio/$n.gba" <<< "3 linked
4 until $work/trio-3/begun
60 quit" & p="$p $!"; done
    for ((i = 0; i < 600 * slower; ++i)); do follower=$(grep -ls "together: begins, player" "$work"/trio-[12]/data/log.txt) && break; sleep 0.1; done
    sleep 1; touch "${follower%/data/log.txt}/from"
    (for ((i = 0; i < 600 * slower; ++i)); do grep -qs "3 players" "$work"/trio-[12]/data/log.txt && break; sleep 0.1; done
        sleep $((10 * slower)); touch "${follower%/data/log.txt}/until"
        for ((i = 0; i < 200 * slower; ++i)); do grep -qs "together: begins, player" "$work"/trio-3/data/log.txt && break; sleep 0.1; done; touch "$work/trio-3/begun") & p="$p $!"
    there "one trio-3 \"$work/games/odd/trio/3.gba\" <<< \"3 linked
30 quit\""; wait $p' &
    else bad "tests/slow.c doesn't compile"; fi
    one_by_one
    # one of three leaves, and the next one is lost while the group begins again: its console never comes, as its large packets are lost
    cp -r "$work/games/odd/trio" "$work/quad"
    cable 'seen() { for ((i = 0; i < 600 * slower; ++i)); do grep -qs "$1" "${@:2}" && return; sleep 0.1; done; }
    nsenter --keep-caps -t $other -n bash -c "tc qdisc add dev there root handle 1: prio priomap 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0
        tc qdisc add dev there parent 1:3 netem loss 100%; tc filter add dev there parent 1: protocol ip u32 match u16 0x0400 0xfc00 at 2 flowid 1:3"
    for n in 1 2 3; do one quad-$n "$work/quad/$((n > 1 ? 2 : 1)).gba" <<< "3 linked
4 until $work/quad-$n/leave
5 quit" & p="$p $!"; done
    seen "leads: 3 players" "$work"/quad-1/data/log.txt "$work"/quad-2/data/log.txt "$work"/quad-3/data/log.txt
    lead=$(grep -l "leads: 3 players" "$work"/quad-[123]/data/log.txt); sleep $((2 * slower))
    # the one that came first: the other one gets its place
    port=$(sed -n "s/.*127.0.0.1:\([0-9]*\) joins.*/\1/p" "$lead" | head -1); gone=$(grep -l "UDP port $port" "$work"/quad-[123]/data/log.txt)
    touch "${gone%/data/log.txt}/leave"; seen "has left" "$lead"
    there "one quad-4 \"$work/quad/3.gba\" <<< \"3 linked
4 quit\"" & q=$!
    seen "10.9.0.2:47720 joins" "$lead"; sleep 1; pkill -TERM -f "^$program launch $work/quad/3.gba"; wait $q
    seen "once more" "$lead"; sleep $((2 * slower)); for n in 1 2 3; do touch "$work/quad-$n/leave"; done; wait $p' &
    one_by_one
    for extension in nes sfc sms md z64; do
        export extension; export button=circle; case $extension in sms) button=cross;; md) button=l1;; esac
        cable 'game="$(ls "$work/games/Test Game "*".$extension")"; export game
    one $extension-1 "$game" $shared <<< "$meets
100 press $button
200 shot @2.png
201 until $work/$extension-2/2.png
201 quit" & a=$!
    there "one $extension-2 \"\$game\" $shared <<< \"\$meets
100 press $button
200 shot @2.png
201 until $work/$extension-1/2.png
201 quit\""; wait $a' &
        one_by_one
    done
    # one crashes, and the other one goes on
    cable 'one survives "$nes" $shared <<< "$meets
61 alone
200 shot @2.png
340 quit" & a=$!
    there "one crashes \"\$nes\" $shared <<< \"\$meets
100 crash\""; wait $a' &
    one_by_one
    # nothing is broadcast, and one knows the other's address; 20 ms each way with some loss
    BITS=32 cable 'tc qdisc add dev here root netem delay 20ms 4ms loss 1%; nsenter --keep-caps -t $other -n tc qdisc add dev there root netem delay 20ms 4ms loss 1%
    one far-1 "$nes" $shared --set lan_peers=nowhere.invalid,10.9.0.2 <<< "$meets
300 press circle
400 shot @2.png
401 until $work/far-2/2.png
401 quit" & a=$!
    there "one far-2 \"\$nes\" $shared <<< \"\$meets
300 press circle
400 shot @2.png
401 until $work/far-1/2.png
401 quit\""; wait $a' &
    one_by_one
    # different games of one console, and one that isn't to be shared, never meet
    cable 'one other-1 "$nes" $shared <<< "300 quit" & a=$!
    one other-2 "$work/games/Test Game (Europe).sfc" $shared <<< "300 quit" & b=$!
    one other-3 "$nes" <<< "300 quit"; wait $a $b' &
    one_by_one
    # four on one computer, all in one game
    cable 'for n in 1 2 3 4; do one "four-$n" "$nes" $shared <<< "3 linked
700 quit" & p="$p $!"; done; wait $p' &
    one_by_one
    # two groups that don't hear of each other until later become one
    cable 'there ip link set there down; for n in 1 2; do one "merged-$n" "$nes" $shared <<< "3 linked
900 quit" & p="$p $!"; done
    there "for n in 3 4; do one merged-\$n \"\$nes\" $shared <<< \"3 linked
900 quit\" & done; wait" & p="$p $!"
    for ((i = 0; i < 300 * slower; ++i)); do
        [ "$(grep -l "together: begins" "$work"/merged-?/data/log.txt 2> /dev/null | wc -l)" = 4 ] && break; sleep 0.1
    done; there ip link set there up; wait $p' &
    one_by_one
    # what comes from strangers does nothing
    cable 'python3 -I tests/stranger.py $((40 * slower)) > $work/stranger & s=$!
    # (the second one comes when they have filled the list of whom the first one heard)
    for n in 1 2; do one "hostile-$n" "$nes" $shared <<< "$meets
700 shot @2.png
710 quit" & p="$p $!"; sleep $((6 * slower)); done; wait $p; kill $s; wait $s' &
    one_by_one
    # one who repeats greetings and passes on what is said to it is never taken for another player
    # (and is quicker: what the two say to each other comes 60 ms later)
    cable 'tc qdisc add dev lo root handle 1: prio priomap 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0; tc qdisc add dev lo parent 1:3 netem delay 60ms
    for way in "47720 47721" "47721 47720"; do
        tc filter add dev lo parent 1: protocol ip u32 match ip sport ${way% *} 0xffff match ip dport ${way#* } 0xffff flowid 1:3
    done
    python3 -I tests/taker.py $((150 * slower)) > $work/taker & s=$!
    for n in 1 2; do one "taken-$n" "$nes" $shared <<< "$meets
100 press circle
200 shot @2.png
201 until $work/taken-$((3 - n))/2.png
201 quit" & p="$p $!"; sleep $((3 * slower)); done; wait $p; kill $s; wait $s' &
    wait
    for name in gb mixed nes sfc sms md z64 far hostile taken; do
        for n in 1 2; do ended $name-$n 0; linked $name-$n; without $name-$n "went apart"; done
    done
    shows gb-1/1 light; shows gb-2/1 light; shows gb-1/2 dark; shows gb-2/2 dark; log gb-1 "not loaded while others"
    shows mixed-1/1 light; shows mixed-2/1 red; shows mixed-1/2 dark; shows mixed-2/2 green
    # a state is the player's own console, with a cable or without: saved before, while linked and after, and loaded after or at another start
    shows gb-1/3 light; shows gb-1/4 dark; without gb-1 "error"
    DATA=$work/gb-1/data play gb-again "$gb" 0 --set game_boy_colors=gray <<< "20 load 2
40 shot @2.png
41 load 1
50 shot @1.png
51 load 2
60 load 3
70 shot @3.png
71 quit"
    shows gb-again/2 light; shows gb-again/1 dark; shows gb-again/3 dark; without gb-1 "error"
    is "what was sent through the cable is kept" "$(kept gb-2)" 42
    for name in nes sfc sms md far taken; do for n in 1 2; do shows $name-$n/1 red; shows $name-$n/2 green; done; done
    for name in z64 hostile; do for n in 1 2; do shows $name-$n/2 red; done; done
    for n in 1 2 3; do ended gone-$n 0; done; without gone-3 "it can't begin"; without gone-1 "it can't begin"
    for n in 1 2 3 4; do ended again-$n 0; linked again-$n; done
    is "again-1 plays with" "$(grep -c "together: begins" "$work/again-1/data/log.txt")" 3
    shows again-1/1 light; shows again-4/1 light; shows again-1/2 dark; shows again-4/2 dark
    for n in 1 2 3; do ended trio-$n 0; done; log trio-3 "of 3"
    is "trio: once the third one is there" "$(grep -h -A9 "leads: 3 players" "$work"/trio-[12]/data/log.txt | grep "^together" | sed -n '2s/ after.*//p')" "together: begins"
    for n in 1 2 3; do ended quad-$n 0; done
    is "quad: after the lost one" "$(grep -h -A9 "once more: 2 players" "$work"/quad-[123]/data/log.txt | grep "^together" | sed -n '2s/ after.*//p')" "together: begins"
    ended survives 0; ended crashes 139; shows survives/2 red
    for n in 1 2 3; do ended other-$n 0; without other-$n "together: begins"; done
    for n in 1 2 3 4; do ended four-$n 0; linked four-$n; done
    grep -q "4 players\|of 4" "$work"/four-?/data/log.txt && ok || bad "four never play together"
    for n in 1 2 3 4; do ended merged-$n 0; linked merged-$n; done
    grep -q "another group has room" "$work"/merged-?/data/log.txt && grep -q "4 players" "$work"/merged-?/data/log.txt && ok || bad "two groups stay apart"
    for n in 1 2; do for name in hostile taken; do without $name-$n "together: 127.0.0.1:47735"; done; done # the strangers' own address
    grep -q "of 2 ports" "$work/taker" && ok || bad "nobody repeated a greeting: $(cat "$work/taker")"
    local sent heard; read -r sent _ heard _ < "$work/stranger"; [ "$sent" -gt 1000 ] && [ "$heard" -gt 0 ] && ok || bad "strangers: $sent sent, $heard heard"
}

parts=${PARTS:-"info consoles ways cards stuck controllers window cores room together"}
part_all() { local each; for each in $parts; do part "part_$each" > "$work/$each.log" 2>&1 & one_by_one; done; wait; }
part_all
grep -l "^graphics: " "$work"/*/data/log.txt "$work"/part/*/data/log.txt 2> /dev/null | xargs -r grep -h "^graphics: " | grep -v llvmpipe | sort | uniq -c
after=$(cd "$work/games" && find . | sort | xargs -d '\n' stat -c '%n %s %Y' | sha256sum)
passed=0 failed=0
is "what is beside the games" "$after" "$before"
for each in $parts; do
    cat "$work/$each.log"
    read -r p f < "$work/part_$each.count" || { echo "FAILED: $each didn't come to its end"; p=0 f=1; }
    passed=$((passed + p)) failed=$((failed + f))
done
# Several copies side by side: each made-up controller (pads.c) is for one of them
if ! command -v xvfb-run > /dev/null || ! command -v cc > /dev/null; then echo "no xvfb-run or no C compiler here: whose the controllers are isn't tested"
elif ! cc -shared -fPIC -O1 -o "$work/pads.so" tests/pads.c; then bad "tests/pads.c doesn't compile"
else
    mkdir "$work/players"
    env -u VK_DRIVER_FILES SCREEN=1920x1080 timeout -k 5 $((300 * slower)) tests/hidden-desktop.sh x11 env __GLX_VENDOR_LIBRARY_NAME=mesa LIBGL_ALWAYS_SOFTWARE=1 \
        python3 -I tests/players.py "$program" "$nes" "$work/players" "$work/pads.so" > "$work/players.log" 2>&1
    grep -v '^[0-9]* [0-9]*$' "$work/players.log"
    read -r good wrong <<< "$(grep '^[0-9]* [0-9]*$' "$work/players.log" || echo "0 1")"
    passed=$((passed + good)) failed=$((failed + wrong))
fi
# The picture of the window and what the desktop knows it by
mkdir -p "$work/icon"
env -u VK_DRIVER_FILES HOME="$work/icon" XDG_CONFIG_HOME="$work/icon" XDG_CACHE_HOME="$work/icon/cache" SDL_AUDIO_DRIVER=dummy RETRO_POGUE_DATA="$work/icon/data" \
    timeout -k 5 $((400 * ${slower:-1})) tests/hidden-desktop.sh x11 python3 -I tests/icon.py "$program" launch "$nes" --windowed
case $? in 0) ok ;; 77) echo "(not tried: the window's picture or what the desktop knows it by, which needs an X server with xprop and xwininfo)" ;; *) bad "the window's picture or what the desktop knows it by" ;; esac
echo "$passed passed, $failed failed"
[ $failed = 0 ]
