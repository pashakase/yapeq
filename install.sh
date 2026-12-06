#!/bin/sh
set -eu
cd "$(dirname "$0")"

make all

dest=/Library/Audio/Plug-Ins/HAL/WaveEQ.driver
if [ -e "$dest" ] || [ -L "$dest" ]; then
    echo "Уже существует $dest. Сначала уберите предыдущую версию." >&2
    exit 1
fi

sudo mkdir -p /Library/Audio/Plug-Ins/HAL
sudo ditto build/WaveEQ.driver "$dest"
sudo chown -R root:wheel "$dest"
codesign --verify "$dest"
echo "Перезагрузите Mac для загрузки WaveEQ."
