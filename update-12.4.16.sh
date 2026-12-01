#!/usr/bin/env bash
# Updates an installation of Ableton Live 12.4.7 (made with install.sh) to Live 12.4.16.
#
# Live 12.4.16 comes from the Push 3 2.4.16 update (update.swu: the file Push 3 downloads
# for its own updates). Its contents are encrypted with a key that is in the Push 3
# system itself: install.sh keeps it in the install folder (.push3-update/); an
# installation made before that has none, and this script then reads it from the Push 3
# recovery image (Push3-RecoveryImage-2.4.7.zip, the one install.sh used) and keeps it there.
#
# What it changes in the installation (the rest, the settings, the licence and the
# libraries stay; Live 12.4.16 takes over the 12.4.7 settings itself on its first start):
#   push3_opt/push3   Live and its files from the update (files that only the
#                     installation has, like the launcher and the cursors, stay)
#   compat_lib        FFmpeg, ICU and Theora as built for 2.4.16
#   shim              the shim made for 12.4.16 (update-12.4.16/shim)
# The old files are kept in .update-12.4.16-backup/; --rollback puts them back.
#
# Usage: ./update-12.4.16.sh [options] [INSTALL_FOLDER]
#   --swu FILE        the Push 3 2.4.16 update (default: update.swu next to this script)
#   --recovery FILE   the Push 3 recovery image, for the key (default: next to this script)
#   --rollback        back to Live 12.4.7 (the files the update replaced)
# Run again on an installation that is already updated, it replaces only the shim (no
# update file needed).
set -euo pipefail
export LC_ALL=C DEBUGFS_PAGER=__none__

SCRIPT_DIR=$(cd "$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")" && pwd)
FILES=$SCRIPT_DIR/update-12.4.16 # this update's files
DATA_HOME=${XDG_DATA_HOME:-$HOME/.local/share}

# The update and what is in it (sw-description of the Push 3 2.4.16 update).
SWU_VERSION=2.4.16
SWU_IMAGE=ableton-os-dev-image-intel-push3.ext4.gz.enc
SWU_KEYS="push3-dev_symmetrickey push3-dev_publickey.pem"
LIVE_OLD_SHA256=8f9052719b35d6add174c2fe9a61897c7115717bc4d3d6623697881976251dc0 # Live 12.4.7
LIVE_NEW_SHA256=ea903aee6dcd87bee3cd63bbbf39157f0c88230a8c81799d9d35fef55c252c93 # Live 12.4.16
PUSH3_BYTES=3685196959 # /opt/push3 in 2.4.16
COMPAT=(libavcodec.so.59.18.100 libavformat.so.59.16.100 libavutil.so.57.17.100 libswresample.so.4.3.100
        libswscale.so.6.4.100 libicudata.so.70.1 libicui18n.so.70.1 libicuuc.so.70.1
        libtheoradec.so.1.1.4 libtheoraenc.so.1.1.2)
SHIM_FILES=(libmenufix.so libpackmeta.so libpathfix.so libmaxstatfix.so max-editor)
BACKUP_NAME=.update-12.4.16-backup
WORK_NAME=.update-12.4.16-work

# --- terminal output (as install.sh) ---------------------------------------------------
STEPS=0 STEP=0 STEP_START=$SECONDS
if [ -t 1 ]; then
    TTY=1 BOLD=$'\e[1m' DIM=$'\e[2m' GREEN=$'\e[32m' RED=$'\e[31m' YELLOW=$'\e[33m' RESET=$'\e[0m'
else
    TTY=0 BOLD="" DIM="" GREEN="" RED="" YELLOW="" RESET=""
fi
clear_line() { [ $TTY = 0 ] || printf '\r\e[K'; }
step() {
    STEP=$((STEP + 1))
    STEP_START=$SECONDS
    if [ "$STEPS" = 0 ]; then printf '%s[%d]%s %s\n' "$BOLD" "$STEP" "$RESET" "$1"
    else printf '%s[%d/%d]%s %s\n' "$BOLD" "$STEP" "$STEPS" "$RESET" "$1"; fi
    [ -z "${LOG:-}" ] || printf '\n== %s [%d/%d] %s\n' "$(date '+%F %T')" "$STEP" "$STEPS" "$1" >> "$LOG"
}
ok() {
    local t=$((SECONDS - STEP_START))
    clear_line
    printf '      %s✓%s %s%s%dm%02ds%s\n' "$GREEN" "$RESET" "${1:+$1  }" "$DIM" $((t / 60)) $((t % 60)) "$RESET"
}
note() { clear_line; printf '      %s%s%s\n' "$YELLOW" "$*" "$RESET"; }
die() {
    DIED=1
    clear_line
    printf '\n%serror:%s %s\n' "$RED$BOLD" "$RESET" "$*" >&2
    [ -z "${LOG:-}" ] || printf 'error: %s\n' "$*" >> "$LOG" 2>/dev/null || true
    exit 1
}
human() { awk -v b="$1" 'BEGIN { if (b >= 1e9) printf "%.1f GB", b / 1e9; else printf "%.0f MB", b / 1e6 }'; }
bar() {
    [ $TTY = 1 ] || return 0
    local done=$1 total=$2 width=40 fill
    [ "$total" -gt 0 ] || total=1
    [ "$done" -le "$total" ] || done=$total
    fill=$((done * width / total))
    printf '\r\e[K      [%s%s] %3d%%  %s of %s' "$(printf '%*s' $fill '' | tr ' ' '#')" \
        "$(printf '%*s' $((width - fill)) '' | tr ' ' '.')" $((done * 100 / total)) "$(human "$done")" "$(human "$total")"
}
# watch_size PID PATH TOTAL: a background command's progress by the size of what it writes.
watch_size() {
    local pid=$1 path=$2 total=$3
    while kill -0 "$pid" 2>/dev/null; do
        bar "$(du -sb "$path" 2>/dev/null | cut -f1 || echo 0)" "$total"
        sleep 0.5
    done
    wait "$pid"
}
answer() {
    answer=""
    read -r -p "$1" answer </dev/tty || { echo; die "no answer; nothing was changed"; }
}
# A typed or dragged-in path (quotes and ~ handled), absolute.
path_answer() {
    local d=$1
    d=${d#"${d%%[![:space:]]*}"} d=${d%"${d##*[![:space:]]}"}
    case $d in \'*\') d=${d:1:-1} ;; \"*\") d=${d:1:-1} ;; file://*) d=${d#file://} ;; esac
    case $d in "~") d=$HOME ;; "~/"*) d=$HOME/${d#"~/"} ;; esac
    realpath -m -- "$d"
}

# --- arguments ---------------------------------------------------------------------------
SWU="" RECOVERY="" ROLLBACK=0 PREFIX=""
while [ $# -gt 0 ]; do
    case $1 in
        --swu) [ $# -ge 2 ] || die "--swu needs a file"; SWU=$(path_answer "$2"); shift 2 ;;
        --recovery) [ $# -ge 2 ] || die "--recovery needs a file"; RECOVERY=$(path_answer "$2"); shift 2 ;;
        --rollback) ROLLBACK=1; shift ;;
        -h | --help) sed -n '2,/^set -euo/p' "$0" | sed '$d; s/^# \{0,1\}//'; exit 0 ;;
        -*) die "unknown option $1 (see --help)" ;;
        *) [ -z "$PREFIX" ] || die "one installation folder only"; PREFIX=$(path_answer "$1"); shift ;;
    esac
done
[ "$(id -u)" != 0 ] || die "run this as your normal user"
for tool in debugfs openssl gzip sha256sum od dd cp realpath; do
    command -v "$tool" >/dev/null || die "$tool is missing (debugfs comes with e2fsprogs)"
done
for f in "${SHIM_FILES[@]}" libswupdate.so.0.1; do
    [ -f "$FILES/shim/$f" ] || die "update-12.4.16/shim/$f is missing: keep the folder as it came"
done

# --- the installation --------------------------------------------------------------------
# A finished Live 12 installation made with install.sh: Live, the shim and the marker.
is_install() {
    [ -x "$1/push3_opt/push3/Live" ] && [ -f "$1/shim/libmenufix.so" ] && [ -f "$1/.ableton-live-linux" ] &&
        grep -q '^Ableton Live 12 for Linux' "$1/.ableton-live-linux"
}
find_installs() {
    local d roots=()
    for d in "$HOME" "/run/media/$(id -un)" /media /mnt; do [ -d "$d" ] && roots+=("$d"); done
    {
        printf '%s\n' "$DATA_HOME/ableton-live-12" "$SCRIPT_DIR/AbletonLive12-portable"
        timeout 60 find "${roots[@]}" -maxdepth 6 \( -name live-home -o -name .cache -o -name .git -o -name node_modules \
            -o -name Trash -o -name '.Trash-*' -o -name .snapshots -o -name proc \) -prune \
            -o -type d -name push3_opt -prune -printf '%h\n' 2>/dev/null || true
    } | while IFS= read -r d; do
        d=$(realpath -e -- "$d" 2>/dev/null) || continue
        ! is_install "$d" || printf '%s\n' "$d"
    done | sort -u
}
live_running() {
    local p exe
    for p in /proc/[0-9]*; do
        exe=$(readlink "$p/exe" 2>/dev/null) || continue
        case $exe in "$PREFIX"/push3_opt/*) return 0 ;; esac
    done
    return 1
}
live_build() {
    case $(sha256sum "$PREFIX/push3_opt/push3/Live" | cut -d' ' -f1) in
        "$LIVE_OLD_SHA256") echo 12.4.7 ;;
        "$LIVE_NEW_SHA256") echo 12.4.16 ;;
        *) echo other ;;
    esac
}
choose_install() {
    local list=() i
    printf '%sLooking for installations of Ableton Live 12...%s\n' "$DIM" "$RESET"
    mapfile -t list < <(find_installs)
    if [ ${#list[@]} = 1 ] && [ ! -t 0 ]; then PREFIX=${list[0]}; return; fi
    if [ ${#list[@]} -gt 0 ]; then
        printf '\n%sWhich installation?%s\n' "$BOLD" "$RESET"
        for i in "${!list[@]}"; do printf '  %s%d%s  %s\n' "$BOLD" $((i + 1)) "$RESET" "${list[i]/#"$HOME"/\~}"; done
        printf '  Or type the folder of another installation.\n'
    else
        printf '\n%sNo installation of Ableton Live 12 was found.%s\n' "$BOLD" "$RESET"
    fi
    while :; do
        if [ ${#list[@]} -gt 0 ]; then answer "Type a number or a folder, or press Enter for 1: "; answer=${answer:-1}
        else answer "Folder of the installation (Enter to stop): "; [ -n "$answer" ] || { echo "Nothing was changed."; exit 0; }; fi
        if [[ $answer =~ ^[0-9]+$ ]] && [ "$answer" -ge 1 ] && [ "$answer" -le ${#list[@]} ]; then PREFIX=${list[answer - 1]}; return; fi
        PREFIX=$(path_answer "$answer")
        is_install "$PREFIX" && return
        printf '  %sNo Live 12 installation made with install.sh in %s.%s\n' "$YELLOW" "$PREFIX" "$RESET"
    done
}

# --- the update file (a cpio archive, "newc" format) ---------------------------------------
# swu_members FILE: "NAME OFFSET SIZE" for each member (OFFSET: where its data starts).
swu_members() {
    local file=$1 off=0 hdr size namesize name data total
    total=$(stat -c %s "$file")
    while [ $((off + 110)) -le "$total" ]; do
        hdr=$(dd if="$file" bs=4096 iflag=skip_bytes,count_bytes skip=$off count=110 status=none)
        case ${hdr:0:6} in 070701 | 070702) ;; *) return 1 ;; esac
        size=$((16#${hdr:54:8})) namesize=$((16#${hdr:94:8}))
        name=$(dd if="$file" bs=4096 iflag=skip_bytes,count_bytes skip=$((off + 110)) count=$((namesize - 1)) status=none)
        [ "$name" != "TRAILER!!!" ] || return 0
        data=$(((off + 110 + namesize + 3) / 4 * 4))
        printf '%s %s %s\n' "$name" "$data" "$size"
        off=$(((data + size + 3) / 4 * 4))
    done
}
# member NAME: OFFSET SIZE of a member (MEMBERS holds swu_members' output).
member() { awk -v n="$1" '$1 == n { print $2, $3; found = 1 } END { exit !found }' <<< "$MEMBERS"; }
member_data() { # member_data OFFSET SIZE: the member's bytes on stdout
    dd if="$SWU" bs=4M iflag=skip_bytes,count_bytes skip="$1" count="$2" status=none
}

# --- the keys from the recovery image ------------------------------------------------------
gpt_partition() {
    local file=$1 n=$2 table esize entry first last
    [ "$(dd if="$file" bs=1 skip=512 count=8 status=none)" = "EFI PART" ] || return 1
    table=$(od -An -t u8 -j 584 -N 8 "$file")
    esize=$(od -An -t u4 -j 596 -N 4 "$file")
    entry=$((table * 512 + (n - 1) * esize))
    first=$(od -An -t u8 -j $((entry + 32)) -N 8 "$file")
    last=$(od -An -t u8 -j $((entry + 40)) -N 8 "$file")
    echo $((first * 512)) $(((last - first + 1) * 512))
}
# partition_from STREAM_COMMAND N OUT: partition N of the disk image the command writes
# to stdout, into OUT with its empty blocks left as holes.
partition_from() {
    local cmd=$1 n=$2 out=$3 range start size pid
    (eval "$cmd" 2>>"$LOG" || true) | head -c 1048576 > gpt.bin
    range=$(gpt_partition gpt.bin "$n") || die "could not read the partition table in the recovery image"
    read -r start size <<< "$range"
    rm -f gpt.bin
    ( (eval "$cmd" 2>>"$LOG" || true) |
        dd of="$out" bs=4M iflag=fullblock,skip_bytes,count_bytes skip="$start" count="$size" conv=sparse status=none ) &
    pid=$!
    while kill -0 $pid 2>/dev/null; do bar "$(stat -c %s "$out" 2>/dev/null || echo 0)" "$size"; sleep 0.5; done
    wait $pid || die "could not read the recovery image"
    [ "$(stat -c %s "$out")" = "$size" ] || die "the recovery image ends early: is it complete?"
}
find_recovery() {
    local z
    [ -z "$RECOVERY" ] || return 0
    for z in "$SCRIPT_DIR"/Push3-RecoveryImage-2.*.zip "$(dirname "$PREFIX")"/Push3-RecoveryImage-2.*.zip; do
        [ -f "$z" ] && { RECOVERY=$z; return 0; }
    done
    printf '\n      This installation has no copy of the Push 3 update key yet (installations made\n'
    printf '      before 2026-11-29). It is read once from the Push 3 recovery image that install.sh\n'
    printf '      used, %sPush3-RecoveryImage-2.4.7.zip%s, and kept in the installation.\n' "$BOLD" "$RESET"
    while :; do
        answer "      Push 3 recovery image (type or drag it here; Enter to stop): "
        [ -n "$answer" ] || { echo "Nothing was changed."; exit 0; }
        RECOVERY=$(path_answer "$answer")
        [ -f "$RECOVERY" ] && return 0
        printf '      %sNo file %s.%s\n' "$YELLOW" "$RECOVERY" "$RESET"
    done
}
keys_from_recovery() {
    local wic need f
    command -v unzip >/dev/null && command -v funzip >/dev/null || die "unzip is missing (it brings funzip)"
    find_recovery
    wic=$(unzip -Z1 "$RECOVERY" 2>/dev/null | grep -m1 -i '\.wic$' || true)
    [ -n "$wic" ] || die "$(basename "$RECOVERY") holds no .wic image (is it the Push 3 recovery image?)"
    need=$((12 * 1000 * 1000 * 1000))
    [ "$(df -Pk "$WORK" | awk 'NR==2 {print $4 * 1024}')" -ge $need ] ||
        die "reading the key needs $(human $need) free in $PREFIX for a while"
    note "Reading the update key from $(basename "$RECOVERY") (a few minutes)"
    partition_from 'unzip -p "$RECOVERY" "$wic"' 2 recovery.img
    "$DEBUGFS" -R "stat /opt/recovery/CombinedImage.zip" recovery.img 2>>"$LOG" | grep 'Size:' >/dev/null ||
        die "no CombinedImage.zip in the recovery image"
    # The device image: straight out of the recovery partition, only its system partition kept.
    partition_from '"$DEBUGFS" -R "cat /opt/recovery/CombinedImage.zip" recovery.img | funzip' 3 rootfs.img
    rm -f recovery.img
    mkdir -p swkey
    for f in $SWU_KEYS; do "$DEBUGFS" -R "dump /etc/swupdate/$f swkey/$f" rootfs.img >/dev/null 2>>"$LOG"; done
    rm -f rootfs.img
    for f in $SWU_KEYS; do [ -s "swkey/$f" ] || die "the recovery image has no Push 3 update key (/etc/swupdate/$f)"; done
    rm -rf "$PREFIX/.push3-update"
    mkdir -m 700 "$PREFIX/.push3-update"
    for f in $SWU_KEYS; do install -m 600 "swkey/$f" "$PREFIX/.push3-update/$f"; done
    rm -rf swkey
}

# --- the uninstaller knows the new entries -----------------------------------------------------
own_entries_in_uninstaller() {
    local u=$PREFIX/uninstall.sh
    [ -f "$u" ] && ! grep -q 'update-12.4.16-backup' "$u" || return 0
    if grep -q '\.update-backup\.part)' "$u"; then
        sed -i 's/\.update-backup\.part)/.update-backup.part | .push3-update | .update-12.4.16-backup | .update-12.4.16-backup.part)/' "$u"
    else
        sed -i 's/| \.ableton-live-linux /| .ableton-live-linux | .push3-update | .update-12.4.16-backup | .update-12.4.16-backup.part /' "$u"
    fi
}
set_marker() { # set_marker VERSION: the "live" line of the install folder's marker
    local m=$PREFIX/.ableton-live-linux
    { grep -v '^live ' "$m" || true; printf 'live %s\n' "$1"; } > "$m.new"
    mv "$m.new" "$m"
}

# --- rollback ----------------------------------------------------------------------------------
rollback() {
    local b=$PREFIX/$BACKUP_NAME f
    [ -d "$b/push3" ] || die "$PREFIX has no backup of Live 12.4.7 ($BACKUP_NAME)"
    ! live_running || die "Live is running from $PREFIX; quit it first"
    rm -rf "$PREFIX/push3_opt/push3.12.4.16"
    mv "$PREFIX/push3_opt/push3" "$PREFIX/push3_opt/push3.12.4.16"
    mv "$b/push3" "$PREFIX/push3_opt/push3"
    for f in "$b"/compat_lib/*; do [ -e "$f" ] && { rm -f "$PREFIX/compat_lib/${f##*/}"; mv "$f" "$PREFIX/compat_lib/"; }; done
    for f in "$b"/shim/*; do [ -e "$f" ] && { rm -f "$PREFIX/shim/${f##*/}"; mv "$f" "$PREFIX/shim/"; }; done
    set_marker 12.4.7
    rm -rf "$PREFIX/push3_opt/push3.12.4.16" "$b"
    printf '%sBack to Live 12.4.7 in %s.%s\n' "$GREEN" "$PREFIX" "$RESET"
}

# --- updating ----------------------------------------------------------------------------------
APPLYING=0
# kill_tree PID: a background command with everything it started.
kill_tree() {
    local c
    for c in $(pgrep -P "$1" 2>/dev/null); do kill_tree "$c"; done
    kill "$1" 2>/dev/null || true
}
on_exit() {
    local status=$? c
    [ $TTY = 0 ] || printf '\e[?25h'
    for c in $(pgrep -P $$ 2>/dev/null); do kill_tree "$c"; done # the pipelines still running
    if [ $APPLYING = 1 ] && [ -n "${PREFIX:-}" ]; then
        # Stopped while files were being replaced: everything back as it was.
        local b=$PREFIX/$BACKUP_NAME.part f
        if [ -d "$b/push3" ]; then
            rm -rf "$PREFIX/push3_opt/push3.failed"
            [ ! -e "$PREFIX/push3_opt/push3" ] || mv "$PREFIX/push3_opt/push3" "$PREFIX/push3_opt/push3.failed"
            mv "$b/push3" "$PREFIX/push3_opt/push3"
            rm -rf "$PREFIX/push3_opt/push3.failed"
        fi
        rm -rf "$PREFIX/push3_opt/push3.new"
        for f in "$b"/compat_lib/* "$b"/shim/*; do
            [ -e "$f" ] || continue
            case $f in */compat_lib/*) cp -a "$f" "$PREFIX/compat_lib/" ;; *) cp -a "$f" "$PREFIX/shim/" ;; esac
        done
        [ ! -f "$b/marker" ] || cp "$b/marker" "$PREFIX/.ableton-live-linux"
        [ ! -f "$b/uninstall.sh" ] || cp "$b/uninstall.sh" "$PREFIX/uninstall.sh"
        rm -rf "$b"
        printf '%sThe update stopped; the installation is as it was before.%s\n' "$YELLOW" "$RESET" >&2
        return_message=1
    fi
    [ "$status" = 0 ] || [ "${DIED:-0}" = 1 ] || [ "${return_message:-0}" = 1 ] ||
        printf '\n%sThe update stopped; nothing was changed.%s\n' "$YELLOW" "$RESET" >&2
    [ -z "${WORK:-}" ] || rm -rf "$WORK"
    exit $status
}
trap on_exit EXIT
trap 'exit 130' INT TERM
trap 'exit 129' HUP

printf '%sAbleton Live 12.4.16 update%s (from the Push 3 %s update)\n\n' "$BOLD" "$RESET" "$SWU_VERSION"
step "Finding the installation"
[ -n "$PREFIX" ] || choose_install
is_install "$PREFIX" || die "no Live 12 installation made with install.sh in $PREFIX"
[ -w "$PREFIX" ] || die "$PREFIX is not writable"
grep -q '^version ' "$PREFIX/.ableton-live-linux" ||
    die "this installation is from an older release: run ./install.sh --update first, then this again"
! live_running || die "Live is running from $PREFIX; quit it first"
LOG=$PREFIX/install.log
printf '\n== %s update-12.4.16.sh from %s in %s\n' "$(date '+%F %T')" "$SCRIPT_DIR" "$PREFIX" >> "$LOG" || die "could not write to $PREFIX"
DEBUGFS=$(command -v debugfs)
exec 9>"$PREFIX/.install.lock"
if command -v flock >/dev/null && ! flock -n 9; then die "an installation or update in $PREFIX is still running"; fi
if [ $ROLLBACK = 1 ]; then ok "${PREFIX/#"$HOME"/\~}"; rollback; exit 0; fi
BUILD=$(live_build)
case $BUILD in
    12.4.7) STEPS=6; ok "Live 12.4.7 in ${PREFIX/#"$HOME"/\~}" ;;
    12.4.16) STEPS=2; ok "Live 12.4.16 in ${PREFIX/#"$HOME"/\~}: already updated, only its shim is replaced" ;;
    *) die "$PREFIX holds neither Live 12.4.7 nor 12.4.16" ;;
esac
WORK=$PREFIX/$WORK_NAME
rm -rf "$WORK"
mkdir -p "$WORK"
cd "$WORK" # debugfs takes output paths without quoting: keep them relative

if [ "$BUILD" = 12.4.7 ]; then
    if [ -z "$SWU" ]; then
        for f in "$SCRIPT_DIR/update.swu" "$SCRIPT_DIR"/*.swu; do [ -f "$f" ] && { SWU=$f; break; }; done
    fi
    [ -n "$SWU" ] && [ -f "$SWU" ] ||
        die "the Push 3 $SWU_VERSION update is missing: put update.swu next to this script (or give it with --swu FILE)"

    step "Getting the update key"
    if [ -s "$PREFIX/.push3-update/push3-dev_symmetrickey" ] && [ -s "$PREFIX/.push3-update/push3-dev_publickey.pem" ]; then
        ok "kept in the installation"
    else
        keys_from_recovery
        ok "read from $(basename "$RECOVERY"), kept in the installation"
    fi
    read -r KEY IV < "$PREFIX/.push3-update/push3-dev_symmetrickey" || true
    [[ ${KEY:-} =~ ^[0-9a-fA-F]{64}$ ]] && [[ ${IV:-} =~ ^[0-9a-fA-F]{32}$ ]] || die "the kept update key is damaged: delete $PREFIX/.push3-update and run this again"

    step "Checking the update"
    MEMBERS=$(swu_members "$SWU") || die "$(basename "$SWU") is not a Push 3 update (.swu)"
    m=$(member sw-description) || die "$(basename "$SWU") has no sw-description"
    read -r o s <<< "$m"
    member_data "$o" "$s" > sw-description
    m=$(member sw-description.sig) || die "$(basename "$SWU") is not signed"
    read -r o s <<< "$m"
    member_data "$o" "$s" > sw-description.sig
    openssl dgst -sha256 -verify "$PREFIX/.push3-update/push3-dev_publickey.pem" -signature sw-description.sig sw-description \
        >/dev/null 2>>"$LOG" || die "$(basename "$SWU") is not signed by Ableton (or the file is damaged)"
    version=$(sed -n 's/^ *version *= *"\([^"]*\)".*/\1/p' sw-description | head -n1)
    [ "$version" = "$SWU_VERSION" ] || die "$(basename "$SWU") is the Push 3 ${version:-?} update; this script is for $SWU_VERSION"
    expected=$(awk -v f="$SWU_IMAGE" '$0 ~ "filename = \"" f "\"" { want = 1 } want && /sha256/ { gsub(/.*= *"|".*/, ""); print; exit }' sw-description)
    m=$(member "$SWU_IMAGE") || die "$(basename "$SWU") has no Live system image"
    read -r IMG_OFF IMG_SIZE <<< "$m"
    [ -n "$expected" ] && [ "$(member_data "$IMG_OFF" "$IMG_SIZE" | sha256sum | cut -d' ' -f1)" = "$expected" ] || die "$(basename "$SWU") is damaged (the system image does not match its checksum)"
    ok "Push 3 $version, signed by Ableton"

    step "Unpacking Live 12.4.16 from it"
    need=$((9 * 1000 * 1000 * 1000))
    [ "$(df -Pk "$WORK" | awk 'NR==2 {print $4 * 1024}')" -ge $need ] || die "the update needs $(human $need) free in $PREFIX"
    ( member_data "$IMG_OFF" "$IMG_SIZE" | openssl enc -d -aes-256-cbc -K "$KEY" -iv "$IV" 2>>"$LOG" | gzip -dc 2>>"$LOG" |
        dd of=rootfs.img bs=4M iflag=fullblock conv=sparse status=none ) &
    pid=$!
    while kill -0 $pid 2>/dev/null; do bar "$(stat -c %s rootfs.img 2>/dev/null || echo 0)" 10737418240; sleep 0.5; done
    wait $pid || die "could not unpack the system image"
    "$DEBUGFS" -R "stat /opt/push3/Live" rootfs.img 2>>"$LOG" | grep 'Size:' >/dev/null || die "the update holds no Live"
    ok

    step "Copying Live out of the image"
    mkdir -p opt lib
    "$DEBUGFS" -R "rdump /opt/push3 opt" rootfs.img >/dev/null 2>>"$LOG" &
    watch_size $! opt "$PUSH3_BYTES" || die "could not copy /opt/push3"
    for f in "${COMPAT[@]}"; do echo "dump /usr/lib/$f lib/$f"; done > libs.cmd
    "$DEBUGFS" -f libs.cmd rootfs.img >/dev/null 2>>"$LOG"
    rm -f rootfs.img
    [ "$(sha256sum opt/push3/Live | cut -d' ' -f1)" = "$LIVE_NEW_SHA256" ] || die "the update's Live is not Live 12.4.16"
    for f in "${COMPAT[@]}"; do [ -s "lib/$f" ] || die "the update has no /usr/lib/$f"; done
    ok "Live 12.4.16"
fi

step "Updating the installation"
B=$PREFIX/$BACKUP_NAME.part
rm -rf "$B"
mkdir -p "$B/shim" "$B/compat_lib"
APPLYING=1
cp -a "$PREFIX/.ableton-live-linux" "$B/marker"
[ ! -f "$PREFIX/uninstall.sh" ] || cp -a "$PREFIX/uninstall.sh" "$B/uninstall.sh"
for f in "${SHIM_FILES[@]}"; do [ ! -e "$PREFIX/shim/$f" ] || cp -a "$PREFIX/shim/$f" "$B/shim/"; done
cp -a "$PREFIX/compat_lib/libswupdate.so.0.1" "$B/compat_lib/" 2>/dev/null || true
if [ "$BUILD" = 12.4.7 ]; then
    for f in "${COMPAT[@]}"; do [ ! -e "$PREFIX/compat_lib/$f" ] || cp -a "$PREFIX/compat_lib/$f" "$B/compat_lib/"; done
    # The new tree: the old one's files (links, no copies), the update's over them.
    APP=$PREFIX/push3_opt/push3
    rm -rf "$APP.new"
    if ! cp -al "$APP" "$APP.new" 2>>"$LOG"; then # a drive without hard links
        rm -rf "$APP.new"
        cp -a "$APP" "$APP.new"
    fi
    cp -al --remove-destination "$WORK/opt/push3/." "$APP.new/" 2>>"$LOG" || cp -a --remove-destination "$WORK/opt/push3/." "$APP.new/"
    mv "$APP" "$B/push3"
    mv "$APP.new" "$APP"
    for f in "${COMPAT[@]}"; do rm -f "$PREFIX/compat_lib/$f"; mv "$WORK/lib/$f" "$PREFIX/compat_lib/$f"; done
fi
for f in "${SHIM_FILES[@]}"; do rm -f "$PREFIX/shim/$f"; cp "$FILES/shim/$f" "$PREFIX/shim/$f"; done
rm -f "$PREFIX/compat_lib/libswupdate.so.0.1"
cp "$FILES/shim/libswupdate.so.0.1" "$PREFIX/compat_lib/"
own_entries_in_uninstaller
set_marker 12.4.16
if [ "$BUILD" = 12.4.7 ]; then
    rm -rf "$PREFIX/$BACKUP_NAME"
    mv "$B" "$PREFIX/$BACKUP_NAME"
else
    rm -rf "$B" # the backup of 12.4.7 from the update stays
fi
APPLYING=0
ok

printf '\n%sLive 12.4.16 is installed in %s.%s\n' "$GREEN$BOLD" "${PREFIX/#"$HOME"/\~}" "$RESET"
[ "$BUILD" = 12.4.16 ] || {
    printf 'On its first start it takes over the settings and the licence of Live 12.4.7.\n'
    printf 'Back to Live 12.4.7: %s --rollback %s\n' "$0" "$PREFIX"
}
