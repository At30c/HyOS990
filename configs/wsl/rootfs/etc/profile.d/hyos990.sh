# HyOS990 WSL: interactive shells of the hyos user start in the repository and say when the first
# setup (hyos990-setup) has not finished.
if [ -n "${PS1:-}" ] && [ "$(id -u)" -ne 0 ]; then
    if [ ! -f "$HOME/.config/hyos990/setup.done" ]; then
        echo 'HyOS990: the first setup has not finished; run: hyos990-setup'
    fi
    if [ "$PWD" = "$HOME" ] && [ -d "$HOME/Git/HyOS990" ]; then
        cd "$HOME/Git/HyOS990" || true
    fi
fi
