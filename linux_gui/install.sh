#!/bin/bash
set -euo pipefail
umask 077
[[ $(uname -m) == x86_64 ]] || { echo 'Требуется Linux x86_64.' >&2; exit 1; }
command -v gpg >/dev/null || { echo 'Установите gnupg.' >&2; exit 1; }
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
export GNUPGHOME="$work/keys"
mkdir "$GNUPGHOME"
if [[ -t 0 ]]; then
    read -rs -p 'Пароль установщика: ' pass; echo
elif [[ ${1:-} == --stdin ]]; then
    read -r pass
elif command -v zenity >/dev/null; then
    pass=$(zenity --password --title='Установка Drone-ID')
else
    echo 'Запустите установщик из терминала.' >&2; exit 1
fi
offset=$(awk '/^__ARCHIVE__$/{print NR+1;exit}' "$0")
if ! tail -n +"$offset" "$0" | gpg --quiet --batch --pinentry-mode loopback --passphrase-fd 3 --no-symkey-cache --output "$work/app.tar.gz" --decrypt 3<<<"$pass"; then
    echo 'Неверный пароль или файл повреждён.' >&2; exit 1
fi
unset pass
tar -xzf "$work/app.tar.gz" -C "$work"
cd "$work"
for f in linux_gui/droneid linux_gui/pluto native/droneid_rx; do
    deps=$(ldd "$f" 2>&1) || { echo "$deps" >&2; exit 1; }
    if [[ $deps == *'not found'* ]]; then
        echo "$deps" >&2
        echo 'Ubuntu 24.04+: sudo apt install libgtk-3-0t64 libwebkit2gtk-4.1-0 libjson-glib-1.0-0 libfftw3-single3 libhackrf0 hackrf libiio0 libad9361-0' >&2
        exit 1
    fi
done
root="$HOME/.local/opt/droneid"
mkdir -p "$root/linux_gui" "$root/native" "$HOME/.local/bin" "$HOME/.local/share/applications"
install -m 755 linux_gui/droneid linux_gui/pluto "$root/linux_gui/"
install -m 755 native/droneid_rx "$root/native/"
install -m 644 linux_gui/{map.html,models.json,README.md} "$root/linux_gui/"
ln -sfn "$root/linux_gui/droneid" "$HOME/.local/bin/droneid"
printf '[Desktop Entry]\nType=Application\nName=Drone-ID SDR\nExec="%s"\nIcon=network-wireless\nTerminal=false\nCategories=Utility;\n' "$root/linux_gui/droneid" > "$HOME/.local/share/applications/droneid.desktop"
echo "Установлено: $HOME/.local/bin/droneid"
if ! command -v hackrf_transfer >/dev/null; then echo 'Для HackRF TX нужен пакет hackrf.'; fi
exit 0
__ARCHIVE__
