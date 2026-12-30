# Sourced by the build scripts. The project has one build folder, build/, and
# it holds one configuration at a time. nr_configure <CMake arguments...>
# configures it ($BUILD, from $ROOT); when the arguments are not those of the
# last time (another type, option or generator) it starts from the beginning.
# Settings, memory cards and logs in the folder stay.
nr_configure() {
    if [ -f "$BUILD/CMakeCache.txt" ] && [ "$(cat "$BUILD/nr_configuration.txt" 2>/dev/null)" != "$*" ]; then
        echo "== not the configuration of the last time: configuring $BUILD from the beginning"
        rm -rf "$BUILD/CMakeCache.txt" "$BUILD/CMakeFiles"
    fi
    cmake -S "$ROOT" -B "$BUILD" "$@"
    printf '%s\n' "$*" > "$BUILD/nr_configuration.txt"
}
