#!/usr/bin/env bash
set -euo pipefail

executable=$1
package=$2
mkdir -p "$package/plugins/platforms"
cp "$executable" LICENSE "$package/"
mkdir -p "$package/licenses"
cp LICENSES/AGPL-3.0.txt "$package/licenses/"

platform_dir=$(find "$MINGW_PREFIX" -path '*/platforms/qwindows.dll' -print -quit)
test -n "$platform_dir"
platform_dir=${platform_dir%/*}
cp "$platform_dir"/{qwindows,qoffscreen}.dll "$package/plugins/platforms/"
printf '[Paths]\nPlugins = plugins\n' > "$package/qt.conf"

# Follow Qt, document backend and MinGW imports, including imports of the platform plugins.
mapfile -d '' -t binaries < <(find "$package" -type f \( -iname '*.dll' -o -iname '*.exe' \) -print0)
for (( index=0; index<${#binaries[@]}; ++index )); do
    imports=$(objdump -p "${binaries[index]}" | awk '/DLL Name:/ {print $3}' | tr -d '\r')
    while IFS= read -r dll; do
        if [[ -n "$dll" && -f "$MINGW_PREFIX/bin/$dll" && ! -e "$package/$dll" ]]; then
            cp "$MINGW_PREFIX/bin/$dll" "$package/"
            binaries+=("$package/$dll")
        fi
    done <<< "$imports"
done
