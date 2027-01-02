# Third-party dependencies are pinned. First-party sources are resolved per build.
linux_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
linux_version=$(<"$linux_dir/../../version.txt")
linux_version=${linux_version%$'\r'}
linux_release=18
if [[ ! "$linux_version" =~ ^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)$ ]]; then
    echo "Invalid Wanxiang version in version.txt: $linux_version" >&2
    return 1
fi

_fcitx=6ba1fa41f281b89f8b2e5596816af5bba6171c3c
_luajit=14d8a7a27dc8c626ab9e7c7e9e50b6df6def4f03

linux_sources=(
    "fcitx5-rime-$_fcitx.tar.gz::https://codeload.github.com/fcitx/fcitx5-rime/tar.gz/$_fcitx"
    "luajit-$_luajit.tar.gz::https://codeload.github.com/LuaJIT/LuaJIT/tar.gz/$_luajit"
)
linux_source_sha256=(
    'd0cf72271c25d680af334ea128a2d68cd190fb5a0658c71aa6f204be18d6f870'
    'daf57ed14e863e70ca202909a4ec4c2fda8e271e6c9dd00c502242ebc4ccbe79'
)

prepare_linux_sources() {
    local sources=$1
    local adapter="$sources/fcitx5-rime-$_fcitx"
    local tree="$sources/wanxiang-sources"
    local evo="$tree/core"
    local lua="$evo/plugins/lua"

    if [[ -n "${WANXIANG_LINUX_SOURCES:-}" ]]; then
        mkdir "$tree"
        tar -xf "$WANXIANG_LINUX_SOURCES" -C "$tree"
    else
        python3 "$linux_dir/fetch-sources.py" "$tree"
    fi
    patch --directory="$adapter" -p1 --batch --forward < "$linux_dir/fcitx5-wanxiang.patch"
    mkdir -p "$lua/thirdparty/luajit" "$evo/plugins/octagram"
    cp -a "$tree/lua/." "$lua/"
    cp -a "$sources/LuaJIT-$_luajit/." "$lua/thirdparty/luajit/"
    cp -a "$tree/octagram/." "$evo/plugins/octagram/"
}

build_linux() {
    local project=$1 sources=$2 build_dir=$3
    cmake -S "$project" -B "$build_dir" -G Ninja \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr \
        -DWANXIANG_VERSION="$linux_version" \
        -DWANXIANG_PACKAGE_RELEASE="$linux_release" \
        -DWANXIANG_FCITX_RIME_SOURCE="$sources/fcitx5-rime-$_fcitx" \
        -DWANXIANG_EVO_SOURCE="$sources/wanxiang-sources/core" \
        -DWANXIANG_SCHEME_SOURCE="$sources/wanxiang-sources/scheme" \
        -DWANXIANG_SOURCE_RECEIPT="$sources/wanxiang-sources/sources.json" \
        -DWANXIANG_REPOSITORY="$linux_dir/../.." \
        -DWANXIANG_DESKTOP_TOOL="$linux_dir/../../shared/tools/desktop_scheme.py" \
        -DWANXIANG_ICON="$linux_dir/../../shared/brand/wanxiang.svg"
    cmake --build "$build_dir" --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-1}"
    ctest --test-dir "$build_dir" -R '^wanxiang-(panel-layout|theme-gallery|resource-page)$' --no-tests=error --output-on-failure
}
