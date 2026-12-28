# Dji_Bichescop — Bichescope для Windows x64

Ветка `win`: WinForms, WebView2 и нативный C-декодер. Запуск — `Bichescope.exe` из доступной для записи папки. При старте проверяются USB-драйверы; [условия автоустановки и ограничения](drivers/README.md). Для карты нужны Edge WebView2, интернет и при необходимости `YANDEX_MAPS_API_KEY`. Журнал `receptions.csv` содержит координаты и идентификаторы, не публикуйте его. TEST TX — только для закрытого экранированного стенда.

### Сборка Windows

Нужны Git Bash, Python 3.14, .NET SDK 8 или совместимый, curl, диск E: для зависимостей и процессор с SSE4.1. Из корня репозитория в Git Bash:

```bash
export TMPDIR="$(cygpath -m "$TEMP")"
python winbuild/bootstrap.py
python winbuild/build.py
bash helpers.sh
python package.py
python verify.py
```

Результат — `../Bichescope.exe`. При запуске компоненты извлекаются автоматически. Проверка `verify.py` запускает отдельную копию, окно, генератор IQ и декодирование контрольных записей без выхода в эфир. [Нативная сборка](winbuild/README.md).

# Dji_Bichescop — Drone-ID для Linux

Приложение на C11 для HackRF и PlutoSDR: приём Drone-ID, проверка CRC, карта, история и CSV. Python не нужен. Приём на HackRF проверен на оборудовании. PlutoSDR проверен на тестовых данных, не на плате.

## Быстрая установка (Ubuntu 24.04 / 26.04)

```sh
sudo apt update
sudo apt install -y git make
git clone https://github.com/girs1982/Dji_Bichescop.git
cd Dji_Bichescop
make deps && make install
~/.local/bin/droneid
```

`make deps` ставит системные библиотеки из APT: GTK 3, WebKitGTK 4.1, JSON-GLib, FFTW3f, libhackrf, libiio **0.x**, libad9361 и утилиты SDR. Сторонние бинарные библиотеки в Git не копируются. Только установка пакетов требует sudo. `make install` устанавливает программу для текущего пользователя, сохраняя журнал. Для запуска из исходников без установки: `make run`.

## Подключение

- **HackRF:** подключите по USB, проверьте `hackrf_info`, выберите HackRF и нажмите «Начать приём». Остановка — «Остановить приём».
- **PlutoSDR:** выберите PlutoSDR. Поле `usb:` редактируется. Для Ethernet замените его на `ip:192.168.1.100`, подставив адрес своей платы. Для сетевого интерфейса через USB обычно `ip:192.168.2.1`. Проверка: `iio_info -s` или `iio_info -u ip:192.168.2.1`. Приём блоками, возможны пропуски.
- **Карта:** нужен интернет. При необходимости задайте `YANDEX_MAPS_API_KEY` в окружении. Не публикуйте ключ и журнал `~/.local/opt/droneid/linux_gui/receptions.csv`.
- **TEST TX:** только синтетические данные в закрытом экранированном стенде. Не подключайте выход передатчика напрямую к приёмнику.

## Проверка без радио

`make test` проверяет обработку IQ, CRC, очередь приёма и декодирование записей из `samples/`. Передача не запускается.

`native/` — декодер и CLI, `linux_gui/` — интерфейс, карта, генератор и клиент Pluto. [Подробности](linux_gui/README.md). Файл `linux_gui/install.sh` — заголовок отдельного архивного установщика, не запускайте его вместо `make install`.

Проект основан на [RUB-SysSec/DroneSecurity](https://github.com/RUB-SysSec/DroneSecurity/tree/9ff819843bee48fb140a0704ec78aff757896dea), оттуда же взяты две контрольные записи. [Лицензия AGPL-3.0](LICENSE).


Прошивка в портапак для избранных [GanstaGame](https://t.me/CODE_GANSTA/220)
