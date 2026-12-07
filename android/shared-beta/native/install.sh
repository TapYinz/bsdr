#!/bin/sh
set -eu
project=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
cache=${XDG_CACHE_HOME:-$HOME/.cache}/bsdr
prefix=${XDG_DATA_HOME:-$HOME/.local/share}/bsdr
if [ "${1:-}" != "--legacy" ]; then
    exec python3 "$project/beta/native/install_optimized.py" "$@"
fi
shift
mkdir -p "$prefix/libexec" "$prefix/bin" "$prefix/lib" "$prefix/licenses" "$HOME/.local/bin"
cp "$project/beta/native/audio_access.py" "$prefix/libexec/bsdr-audio-access.py"
cp "$cache/build/native/bin/bsdr" "$prefix/bin/bsdr.new"
mv -f "$prefix/bin/bsdr.new" "$prefix/bin/bsdr"
# Package third-party runtime libraries; ordinary C/C++ system libraries stay OS-provided.
export LD_LIBRARY_PATH="$prefix/lib:$prefix/rtl-runtime/usr/lib/aarch64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
python3 - "$prefix" <<'PY'
import pathlib,subprocess,shutil,sys
prefix=pathlib.Path(sys.argv[1])
lines=subprocess.check_output(['ldd',str(prefix/'bin/bsdr')],text=True)
for line in lines.splitlines():
    words=line.split()
    if 'not found' in line: raise SystemExit('Unresolved runtime dependency: '+line)
    if len(words)<3 or words[1]!='=>': continue
    name,path=words[0],pathlib.Path(words[2])
    if name.startswith(('libc.so','libm.so','libstdc++','libgcc_s','libpthread','libdl.so','librt.so')): continue
    target=prefix/'lib'/name
    if path.resolve()!=target.resolve(): shutil.copy2(path,target)
PY
cp "$cache/sources/dsd-neo/LICENSE" "$prefix/licenses/dsd-neo-LICENSE"
cp "$cache/sources/mbelib-neo/LICENSE" "$prefix/licenses/mbelib-neo-LICENSE"
cp "$project/beta/native/THIRD-PARTY.txt" "$prefix/licenses/THIRD-PARTY.txt"
cat > "$HOME/.local/bin/bsdr" <<'LAUNCHER'
#!/bin/sh
prefix=${XDG_DATA_HOME:-$HOME/.local/share}/bsdr
export LD_LIBRARY_PATH="$prefix/lib:$prefix/rtl-runtime/usr/lib/aarch64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export BSDR_RTL_SDR="$prefix/rtl-runtime/usr/bin/rtl_sdr"
mkdir -p "${XDG_STATE_HOME:-$HOME/.local/state}/bsdr"
export BSDR_RTL_LOG="${XDG_STATE_HOME:-$HOME/.local/state}/bsdr/rtl.log"
exec "$prefix/bin/bsdr" --decode "$@"
LAUNCHER
chmod +x "$HOME/.local/bin/bsdr"
echo "Installed native BSDR: $HOME/.local/bin/bsdr"
config=${XDG_CONFIG_HOME:-$HOME/.config}/bsdr
mkdir -p "$config"
if [ ! -e "$config/aliases.tsv" ]; then cp "$project/beta/config/aliases.tsv" "$config/aliases.tsv"; fi

# Examples stay outside the user's config, and are never selected automatically.
mkdir -p "$prefix/profiles"
cp "$project"/beta/config/profiles/*.ini "$project"/beta/config/profiles/*.audience.tsv "$prefix/profiles/"

# Install the user app-menu entry and original BSDR artwork.
python3 "$project/beta/native/install_desktop.py"
