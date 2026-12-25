#!/bin/bash
# The simulator on Windows, without Linux or WSL: run_sim.sh itself, on a copy of this tree, with zig as its g++.
# Needs Git for Windows (its bash and perl) and zig (ziglang.org: unpacked, nothing to install; written with 0.17.1). In Git Bash:
#   ZIG=/c/tools/zig/zig.exe tests/sim/windows/run.sh [folder]           every test, as run_sim.sh
#   ZIG=/c/tools/zig/zig.exe tests/sim/windows/run.sh --menu [folder]    docs/menu.json, as tools/export_menu.sh (needs Python too)
# Everything it writes goes into kerosene-sim, a folder it makes in the one you name, or in %LOCALAPPDATA%\Temp. About 1 GB
# stays there, so the next run is quicker: delete it when you're done. One run at a time in it. Its path may have no space
# (the theme checks read paths back word by word). The game isn't touched, and no window opens: every Windows call Kerosene
# makes goes to the simulator's own stand-ins, as on Linux.
set -eu
here=$(cd "$(dirname "$0")" && pwd); tree=$(cd "$here/../../.." && pwd)
ZIG=$(command -v "${ZIG:-zig}") || { echo "zig not found: set ZIG=path/to/zig.exe (https://ziglang.org/download)"; exit 1; }
ZIG=$(cygpath -au "$ZIG")
job=tests/sim/run_sim.sh
if [ "${1:-}" = --menu ]; then job=tools/export_menu.sh; shift; fi
folder=${1:-$(cygpath -u "$(cygpath -ms "$LOCALAPPDATA")")/Temp}
folder=$(cd "$folder" && pwd)
work=${folder%/}/kerosene-sim; copy=$work/tree; sim=$copy/tests/sim; note=$work/made-by-run.sh.txt
case $work in *" "*) echo "the path has a space in it: $work"; exit 1;; esac
up=$(cd "$folder" && pwd -P)
while [ -n "$up" ]; do  # -ef: the same folder, also by a link or in other letters
    if [ "$up" -ef "$tree" ]; then echo "that's inside the tree itself, name another folder: $work"; exit 1; fi
    up=${up%/*}
done
# It empties parts of that folder on every run, so it only ever uses one that it made itself.
if [ -e "$work" ] && [ ! -f "$note" ]; then echo "$work wasn't made by this script, so it stays as it is: name another folder"; exit 1; fi
mkdir -p "$work/tmp"
echo "Made by Kerosene's tests/sim/windows/run.sh: a copy of the tree, and compiled files. Can be deleted." > "$note"
rm -rf "$copy" "$work/bin"; mkdir -p "$copy/tools" "$work/bin"
cp -r "$tree"/{src,include,sdk,tests,data,examples,docs} "$copy/"
for t in "$tree"/tools/*; do case $t in */bin | */re) ;; *) cp -r "$t" "$copy/tools/" ;; esac; done  # those two can be big, no test needs them
cd "$copy"

# In the copy only: line ends as on Linux; Kerosene's Windows-only parts stay off, as on Linux (undefining _WIN32 itself
# would break the C++ library); /tmp is a folder beside the tests; and what the C++ library of Windows has under the same
# name, or does another way, goes to compat.h's own.
find . -type f \( -name '*.cpp' -o -name '*.h' -o -name '*.inl' -o -name '*.inc' -o -name '*.ini' -o -name '*.txt' -o -name '*.json' \
    -o -name '*.md' -o -name '*.def' -o -name '*.py' -o -name '*.pl' -o -name '*.mjs' \) -print0 | xargs -0 sed -i 's/\r$//'
find src include tests examples -type f \( -name '*.cpp' -o -name '*.h' -o -name '*.inl' \) ! -path 'tests/sim/windows/*' -print0 |
    xargs -0 sed -i -E 's/\b_WIN32\b/KEROSENE_SIM_NOT_WINDOWS/g; s#"/tmp/#"simtmp/#g; s/\bmkdir\(([^;]*), ?0755\)/compat_mkdir(\1)/g'
sed -i -E 's/\brename\(simPath/compat_rename(simPath/g; s/\b_wfopen\(const/sim_wfopen(const/; s/\b_wcsnicmp\(const/sim_wcsnicmp(const/' "$sim/shim/windows.h"
printf '%s\n' '#define _wfopen sim_wfopen' '#define _wcsnicmp sim_wcsnicmp' >> "$sim/shim/windows.h"
sed -i -E 's/\bfclose\(g_drawOut\)/compat_fclose(g_drawOut)/g' "$sim/sim.cpp"

# The name lists, and the native list: from the SDK's natives.h, so no ViceHook checkout is needed.
mkdir -p "$sim/simtmp" "$work/vicehook/sdk"
grep -vE '^\s*(#|$)' data/vehicles.txt | cut -d'|' -f2 | sort -u > "$sim/simtmp/veh_names.txt"
grep -vE '^\s*(#|$|Animals)' data/peds.txt | cut -d'|' -f2 | sort -u > "$sim/simtmp/kits.txt"
rm -rf "$work/vicehook/sdk/inc"; cp -r sdk/vicehook/inc "$work/vicehook/sdk/inc"
(cd "$sim" && perl windows/native_db.pl ../../sdk/vicehook/inc/natives.h native_db.inc *.cpp)
sed -i -E 's/^python3 gen_native_db\.py .*/: the native list is made already/' "$sim/run_sim.sh" tools/export_menu.sh

# run_sim.sh's g++, and its python3 (Windows has a python3.exe that only opens the Store; python.org's is called python).
tr -d '\r' < "$here/g++" > "$work/bin/g++"; chmod +x "$work/bin/g++"
if ! python3 -c "" > /dev/null 2>&1; then
    PATH=$(printf %s "$PATH" | tr ':' '\n' | grep -v 'Microsoft/WindowsApps' | paste -sd: -)
    if python -c "" > /dev/null 2>&1; then printf '#!/bin/sh\nexec python "$@"\n' > "$work/bin/python3"; chmod +x "$work/bin/python3"
    elif [ "$job" = tools/export_menu.sh ]; then echo "--menu needs Python too, for tools/fix_menu_export.py: https://www.python.org/downloads"; exit 1; fi
fi
export ZIG PATH="$work/bin:$PATH" TMPDIR="$work/tmp"
export VICEHOOK="$(cygpath -m "$work/vicehook")" KEROSENE_SIM_COMPAT="$(cygpath -m "$sim/windows")"
export ZIG_GLOBAL_CACHE_DIR="$(cygpath -m "$work/zig-cache")" ZIG_LOCAL_CACHE_DIR="$(cygpath -m "$work/zig-cache")"
"$ZIG" c++ -target x86_64-windows-gnu -O1 -std=c++17 -I"$KEROSENE_SIM_COMPAT" -c "$KEROSENE_SIM_COMPAT/compat.cpp" -o "$KEROSENE_SIM_COMPAT/compat.o"
if [ "$job" = tools/export_menu.sh ]; then rm -f "$copy/docs/menu.json"; fi  # so that only a new one can go back
bash "$copy/$job"
if [ "$job" = tools/export_menu.sh ]; then cp "$copy/docs/menu.json" "$tree/docs/menu.json"; fi
