# Свой HTML / Custom HTML

В свойствах источника выбери файл в поле «Свой HTML». Пример: `data/themes/example.html`
(после установки: `C:\ProgramData\obs-studio\plugins\windows-music\data\themes\`). Скопируй его в свою папку и меняй копию.

- Один файл: CSS и JS пиши внутри (соседние файлы не раздаются; картинки вставляй как `data:`).
- После правки файла нажми «Перезагрузить оверлей».
- Подключай только те HTML, которым доверяешь.

## Данные / Data

`new EventSource('/events?id=' + id)`, где `id` берётся из адреса страницы.

- `config`: настройки источника (`app`, `hide_paused`, `hide_delay`, `position`, `scale` ...). Ключи, которые не меняли, могут отсутствовать.
- `sessions`: `{ sessions: [{ id, app, title, artist, album, playing, cover, pos, dur, upd }] }`.
  `pos`/`dur` в миллисекундах, `upd` — время замера (unix ms). Обложка: `/cover/<cover>`.

Положение, стиль и прочие настройки карточки свой HTML должен обрабатывать сам.
