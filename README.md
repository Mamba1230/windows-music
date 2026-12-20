# Windows Music Overlay

**Плагин OBS Studio: оверлей «Сейчас играет» для стрима и записи. Показывает трек из любого плеера и сервиса, который отображается в медиа-панели Windows.**

**OBS Studio plugin: a "Now Playing" music overlay for streams and recordings. Shows the current track from any player or service that appears in the Windows media controls.**

🇷🇺 [Русский](#русский) · 🇬🇧 [English](#english)

> Сторонний плагин, не является частью OBS Studio и не связан с проектом OBS. / A third-party plugin, not part of OBS Studio and not affiliated with the OBS Project.

![Появление, смена трека, пауза](docs/demo.gif)
![Настройки положения и размера](docs/demo-settings.gif)

---

## Русский

### Что это

Добавляет в OBS источник **Windows Music**: красивую карточку с обложкой, названием трека, исполнителем и полоской прогресса. Данные берутся напрямую из системных медиасессий Windows (GSMTC / SMTC), поэтому **не нужны ни API-ключи, ни авторизация, ни отдельные программы вроде Now Playing-ботов**.

### Работает с любыми сервисами

Всё, что показывает трек в медиа-панели Windows (регулятор громкости, экран блокировки, клавиши Play/Pause), попадёт в оверлей:

- **Spotify**, **Яндекс Музыка**, **VK Музыка**, **Apple Music**, **YouTube Music**, **SoundCloud**, **Tidal**, **Deezer**
- **YouTube**, **Twitch VOD** и любые сайты с музыкой в **Chrome / Edge / Firefox / Brave / Opera / Яндекс Браузере**
- Плееры: **Windows Media Player / Медиаплеер**, **foobar2000**, **AIMP**, **VLC**, **MusicBee** и другие

> Некоторым настольным плеерам (foobar2000, AIMP, VLC, MusicBee) интеграцию с Windows нужно включить в настройках или через плагин. Если плеер виден в медиа-панели Windows, он виден и в оверлее.

### Возможности

- 🎯 **Выбор источника:** показывать музыку из любого приложения или только из выбранного (например, только Spotify, а не видео в браузере).
- 🙈 **Скрытие на паузе:** карточка не висит на экране, пока музыка остановлена; задержка скрытия настраивается (0 = сразу).
- 📍 **Положение:** любой угол, верх/низ по центру, центр или **свободное размещение X/Y**. Источник можно двигать и мышкой в превью OBS.
- 🎨 **Оформление:** размер карточки, отступ, прогресс-бар, анимированный эквалайзер, акцентный цвет **автоматически из обложки** или свой.
- 🔄 **Настройки применяются сразу:** страницу оверлея обновлять вручную не нужно.
- 🧩 **Несколько оверлеев:** на разных сценах можно поставить несколько источников с разными настройками.
- 🪶 **Ничего не требует:** без интернета, без аккаунтов, всё работает локально (`127.0.0.1`).

### Установка

1. Скачай `windows-music-<версия>-setup.exe` из раздела [Releases](../../releases).
2. Закрой OBS и запусти установщик.
3. В OBS: **Источники → + → Windows Music**.
4. Включи музыку. Карточка появится сама.

Установка вручную: скопируй папку `windows-music` в `C:\ProgramData\obs-studio\plugins\`.

### Настройки источника

| Настройка | Что делает |
|---|---|
| Источник музыки | Любое приложение или конкретное (список заполняется из того, что сейчас играет) |
| Скрывать на паузе / через N секунд | Прячет карточку при остановке музыки |
| Положение, X/Y, отступ | Где на экране стоит карточка |
| Размер карточки | 50–300 % |
| Прогресс-бар, эквалайзер | Включить/выключить |
| Акцентный цвет | Из обложки или свой |
| Ширина/высота, FPS | Размер внутренней области оверлея (по умолчанию 1920×1080, весь холст) |

### Как это работает

```
MusicWatcher.exe (C#, GSMTC)  → JSON →  плагин OBS (C++)  → SSE →  оверлей (HTML/JS)
 все медиасессии Windows              локальный сервер 127.0.0.1    выбирает трек по настройкам
```

Watcher запускается вместе с OBS и закрывается вместе с ним. Если встроенный браузер недоступен, адрес оверлея показан в свойствах источника, его можно вставить в обычный **Browser Source**.

### Требования

- Windows 10 (1809+) или Windows 11, x64
- OBS Studio 31.x (проверено на 31.1.1)

### Ограничения

- Для браузеров виден сам браузер, а не конкретная вкладка (ограничение Windows).
- Установщик большой (~десятки МБ), потому что watcher включает .NET.
- Установщик и `MusicWatcher.exe` пока не подписаны цифровой подписью, поэтому Windows SmartScreen может показать предупреждение.

### Сборка из исходников

Нужны: Visual Studio 2022 (C++ и Windows SDK 10.0.22621+), CMake 3.28+, .NET 8 SDK, Inno Setup 6.

```powershell
Set-ExecutionPolicy -Scope Process Bypass
.\scripts\build.ps1
```

Результат: `release\windows-music-<версия>-setup.exe`.

### Частые вопросы

**Карточка не появляется.** Открой `http://127.0.0.1:17420/overlay` в браузере (страница должна открыться), затем проверь журнал OBS (Справка → Файлы журнала) по строкам `[windows-music]`.

**Показывает не тот плеер.** В свойствах источника выбери конкретное приложение в списке «Источник музыки».

**Карточка не скрывается на паузе.** Проверь «Скрыть через (секунд после паузы)»: значение 0 скрывает сразу.

### Как создан проект (использование ИИ)

Код плагина (C++, C#, HTML/JS) в значительной части написан ИИ-ассистентом **Claude** (Anthropic) в диалоге с автором. Автор задавал требования и поведение, собирал проект на Windows, тестировал в OBS 31.1.1 с реальными сервисами и сообщал о найденных проблемах, по которым код дорабатывался. Код не прошёл независимый аудит. Если найдёшь ошибку, пожалуйста, создай [issue](../../issues).

### Сообщить об ошибке

Открой [issue](../../issues) в этом репозитории: укажи версию OBS, Windows и плеер/сервис, а также строки `[windows-music]` из журнала OBS (Справка → Файлы журнала).

---

## English

### What is it

Adds a **Windows Music** source to OBS Studio: a clean now-playing card with cover art, track title, artist and a progress bar. It reads the track straight from Windows media sessions (GSMTC / SMTC), so **no API keys, no logins and no extra now-playing bots are needed**.

### Works with any service

Anything that shows up in the Windows media controls (volume flyout, lock screen, media keys) shows up in the overlay:

- **Spotify**, **Yandex Music**, **VK Music**, **Apple Music**, **YouTube Music**, **SoundCloud**, **Tidal**, **Deezer**
- **YouTube** and any music website in **Chrome, Edge, Firefox, Brave, Opera, Yandex Browser**
- Desktop players: **Windows Media Player**, **foobar2000**, **AIMP**, **VLC**, **MusicBee** and more

> Some desktop players need Windows integration enabled in their settings or via a plugin. If the player is visible in the Windows media controls, it is visible in the overlay.

### Features

- **Pick the source app**: any app, or only the one you choose (e.g. Spotify only, ignore browser videos).
- **Hide when paused**, with an adjustable delay (0 = instantly).
- **Position**: any corner, top/bottom center, center, or **free X/Y placement**; you can also drag the source in the OBS preview.
- **Styling**: card size, margin, progress bar, animated equalizer, accent color **picked from the cover art** or custom.
- **Live settings**: changes apply immediately, no manual browser refresh.
- **Multiple overlays** with different settings.
- **Fully local**: works offline on `127.0.0.1`, no accounts.

### Install

1. Download `windows-music-<version>-setup.exe` from [Releases](../../releases).
2. Close OBS and run the installer.
3. In OBS: **Sources → + → Windows Music**.
4. Play some music, the card appears automatically.

Manual install: copy the `windows-music` folder to `C:\ProgramData\obs-studio\plugins\`.

### Requirements

- Windows 10 (1809+) or Windows 11, x64
- OBS Studio 31.x (tested on 31.1.1)

### Limitations

- For browsers, the browser app is identified, not a specific tab (a Windows limitation).
- The installer is large because the watcher bundles .NET.
- The installer and `MusicWatcher.exe` are not code-signed yet, so Windows SmartScreen may warn you.

### Build from source

Requires Visual Studio 2022 (C++ workload, Windows SDK 10.0.22621+), CMake 3.28+, .NET 8 SDK and Inno Setup 6.

```powershell
Set-ExecutionPolicy -Scope Process Bypass
.\scripts\build.ps1
```

### How this project was made (AI disclosure)

A large part of the code (C++, C#, HTML/JS) was written by the AI assistant **Claude** (Anthropic) in conversation with the author. The author defined the requirements and behavior, built the project on Windows, tested it in OBS 31.1.1 with real services, and reported the problems that were then fixed. The code has not been independently audited. If you find a bug, please open an [issue](../../issues).

### Reporting bugs

Open an [issue](../../issues) in this repository with your OBS and Windows versions, the player/service used, and the `[windows-music]` lines from the OBS log (Help → Log Files).

---

## Лицензия / License

GPL-2.0-or-later, см. [LICENSE](LICENSE). Использует [cpp-httplib](https://github.com/yhirose/cpp-httplib) (MIT, [лицензия](src/third_party/LICENSE-cpp-httplib.txt)) и шаблон [obs-plugintemplate](https://github.com/obsproject/obs-plugintemplate).

---

<sub>**Keywords:** OBS plugin, OBS Studio plugin, now playing, currently playing, music overlay, now playing overlay, OBS music, OBS Spotify, Spotify now playing, Yandex Music, Яндекс Музыка, VK Music, Apple Music, YouTube Music, SoundCloud, Windows media session, GSMTC, SMTC, SystemMediaTransportControls, media controls, track display, song overlay, stream widget, streamer tools, Twitch, YouTube streaming, Kick, Windows 10, Windows 11, плагин OBS, оверлей музыки, что сейчас играет, трек на стриме, музыка для стрима, виджет музыки OBS, оверлей Spotify для OBS.</sub>
