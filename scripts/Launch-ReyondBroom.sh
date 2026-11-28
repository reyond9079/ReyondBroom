#!/usr/bin/env sh
set -eu
cd -- "$(dirname -- "$0")"
backend=${REYONDBROOM_VIDEO_BACKEND:-auto}
if [ "$backend" = auto ] && [ ! -f linux-sdl2-build ] &&
    [ -n "${DISPLAY:-}" ] && [ -n "${WAYLAND_DISPLAY:-}" ]; then
    case ":${XDG_CURRENT_DESKTOP:-}:" in
        *:KDE:*|*:plasma:*)
            # Native EGL can stall on NVIDIA under KWin. Use XWayland where available.
            if [ -r /proc/driver/nvidia/version ] || [ "${__GLX_VENDOR_LIBRARY_NAME:-}" = nvidia ]; then
                backend=x11
            fi
            ;;
    esac
fi
case "$backend" in
    auto) ;;
    x11|wayland)
        if [ -f linux-sdl2-build ]; then
            export SDL_VIDEODRIVER="$backend"
        elif [ "$backend" = x11 ]; then
            set -- +set vid_renderer gl "$@"
        else
            set -- +set vid_renderer wlgl "$@"
        fi
        ;;
    *) printf '%s\n' 'REYONDBROOM_VIDEO_BACKEND must be auto, x11 or wayland.' >&2; exit 2 ;;
esac
exec ./fteqw-gl64 -ftebroom-child-processes -window -nohome -noupdates -condebug -basedir "$PWD" +exec ftebroom.cfg "$@"
