# Prismium

Prismium — лаунчер Minecraft Java для Windows, macOS и Linux с группами модов, ярлыками миров и пресетами оформления. Проект основан на [Prism Launcher 12](https://github.com/PrismLauncher/PrismLauncher).

## Скачать Prismium

Готовые сборки находятся в разделе [Releases](https://github.com/murddude/PrismLauncher-Fork/releases).

- **Windows 11 x64** — установщик `Prismium-Windows11-x64.exe` или переносимая версия в ZIP.
- **macOS 13+** — универсальный DMG для Apple Silicon и Intel. Откройте образ и перетащите Prismium в «Программы». ZIP содержит то же приложение. Сборка подписана ad hoc и не нотарифицирована Apple.
- **Linux x86_64** — скачайте AppImage и разрешите запуск файла как программы. Также доступен переносимый архив `.tar.gz`.

## Что добавлено

- Группы для модов, ресурспаков и шейдеров. В главном окне есть сгруппированный и свободный режимы расположения карточек.
- Ярлыки миров и серверов в общей сетке сборок. Ярлык можно переименовать, перенести в группу и настроить показ его версии или адреса.
- Загрузки в главном окне с прогрессом и возможностью повторить прерванную задачу, когда она поддерживает повтор.
- Поиск по настройкам и отдельные значки загрузок для встроенных тем.
- Снимки сборок перед обновлениями и ручное восстановление через контекстное меню. При ручном создании можно включить миры. Откат к снимку без миров сохраняет текущие миры.
- Настройки отображения версии, загрузчика и времени игры, выбор стороны панели экземпляра, шрифты лаунчера и папка для пользовательских шрифтов.
- Пресеты оформления во вкладке **Внешний вид**, включая «Темный» и «Зимний». Свои пресеты можно сохранить, переименовать и удалить.
- Автономные аккаунты, Ely.by и вход через свой сервер Yggdrasil. В сведениях об аккаунте можно скопировать UUID и цвет метки игрока. Для аккаунтов Microsoft доступен поиск скина по нику с предпросмотром.
- Дополнительные загрузчики модов для старых версий Minecraft, первоапрельские версии и экспериментальная поддержка Horizon на Linux x86_64.
- Русский перевод добавленных элементов интерфейса.

## Сборка на Linux

Клонируйте ветку `fork-12-port` с подмодулями. В существующей копии можно выполнить `git submodule update --init --recursive`. Архив исходников `Prismium-source-*.tar.gz` из релиза содержит подмодули.

Нужны компилятор C++20, CMake, Ninja, JDK, Qt 6 с NetworkAuth и SVG, Extra CMake Modules, OpenSSL, zlib, libarchive, cmark, qrencode, toml++ и GameMode. Подробности об инструментах и пакетах есть в [инструкции Prism Launcher по сборке](https://prismlauncher.org/wiki/development/build-instructions).

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX="$HOME/.local/opt/prism-launcher-fork" \
  -DLauncher_ENABLE_JAVA_DOWNLOADER=ON \
  -DLauncher_BUILD_PLATFORM=community-fork
cmake --build build --parallel
cmake --install build
```

Для первого запуска в отдельном каталоге данных:

```sh
"$HOME/.local/opt/prism-launcher-fork/bin/prismlauncher" \
  --dir "$HOME/.local/share/PrismLauncher-Fork"
```

Форк использует собственную нумерацию тегов. Номер 12.0.0 в сборке берётся из исходников Prism Launcher.

### Сервисы и локальные ресурсы

- По умолчанию параметры `Launcher_MSA_CLIENT_ID`, `Launcher_CURSEFORGE_API_KEY` и `Launcher_IMGUR_CLIENT_ID` пусты. Для соответствующих сервисов укажите свои значения при конфигурации CMake. При повторной сборке из старого каталога проверьте эти параметры в локальном кэше CMake.
- Автообновление с GitHub включается при настройке собственного репозитория обновлений и артефакта. Для этой версии они не настроены.
- На Linux загрузчик Java можно включить флагом `-DLauncher_ENABLE_JAVA_DOWNLOADER=ON`. Сборка лаунчера и запуск Minecraft используют разные Java. Версия Java для игры зависит от конкретной сборки.
- При первом запуске используются тема [Prismium Lime](extras/prismium-themes/lime) и набор иконок [Ore UI](extras/ore-ui). В разделе **Внешний вид** можно выбрать иконку лаунчера и изменить тему.
- Для своего оформления откройте **Папки → Шрифты** или **Папки → Наборы котов**. Публичный архив использует системный шрифт и встроенный фон. Файл [Minecraft Seven с сервера Minecraft](https://resources.download.minecraft.net/3d/3d009535ec7860c29603cd66cdb4db5c8b4aefd2) скачивается без расширения. Если до первого запуска положить файлы под именами `fonts/MinecraftSeven.ttf` и `catpacks/Minecraft Woods.png` в каталог данных, они станут исходным выбором. В уже настроенной копии шрифт и фон выбираются на вкладке **Внешний вид**.
- Horizon использует клиент из внешнего проекта и зависит от доступности совместимого релиза и ресурсов игры.

## Публикация релизов

Workflow [Prismium Release](.github/workflows/prismium-release.yml) собирает и тестирует пакеты на трёх платформах. Публикация запускается тегом вида `prismium-v12.0.0` после успешной сборки всех пакетов. В релиз также входят исходники с подмодулями и `SHA256SUMS.txt`. Для Microsoft задайте OAuth Client ID вашего приложения в переменной репозитория `PRISMIUM_MSA_CLIENT_ID`.

## Пробная сборка для Windows 11 x64

После загрузки репозитория на GitHub откройте **Actions → Fork Windows x64 → Run workflow**. Сборка запускается также для тегов `fork-v*-windows-preview`. Workflow собирает проект на Windows, запускает тесты и загружает два артефакта.

- **EXE.** Скачайте `Prismium-Windows11-x64-EXE` и запустите `Prismium-Windows11-x64.exe` из скачанного архива. Он распакует лаунчер в выбранную папку и добавит ярлык в меню «Пуск». По умолчанию используется `%LOCALAPPDATA%\Programs\PrismLauncherFork`.
- **ZIP.** Скачайте `Prismium-Windows-x64-Portable`, распакуйте в отдельную папку и запустите `prismlauncher.exe`.

Сборка из приватного репозитория включает вход через Microsoft, шрифт Minecraft Seven и дополнительные темы и иконки экземпляров из `extras/windows-appearance`.

Файл `portable.txt` сохраняет данные и сборки в выбранной папке. При отсутствии библиотек среды выполнения установите [Microsoft Visual C++ Redistributable x64](https://learn.microsoft.com/en-us/cpp/windows/latest-supported-vc-redist/). Пакеты не подписаны. Автоматическая установка Horizon рассчитана на Linux x86_64.

## Лицензия и авторы

Код распространяется по [лицензии проекта](LICENSE). Сведения о сторонних компонентах сохранены в [COPYING.md](COPYING.md). Форк основан на работе авторов [Prism Launcher](https://github.com/PrismLauncher/PrismLauncher), PolyMC и MultiMC. История и исходные уведомления об авторстве сохранены.
