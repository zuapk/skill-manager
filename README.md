# Skill Manager

Лёгкий портативный менеджер AI-скиллов (`SKILL.md`) для Windows на **C++20**, **Dear ImGui** и **DirectX 11** в тёмной теме **Material You**.

[![Build & Test (Windows)](https://github.com/zuapk/skill-manager/actions/workflows/build.yml/badge.svg)](https://github.com/zuapk/skill-manager/actions/workflows/build.yml)
![Platform](https://img.shields.io/badge/platform-Windows%20x64-0078D4?style=flat)
![Standard](https://img.shields.io/badge/C%2B%2B-20-blue?style=flat)
![License](https://img.shields.io/badge/license-MIT-green?style=flat)

---

## Возможности

- **Быстрый рекурсивный поиск `SKILL.md`** — асинхронное сканирование выбранной папки через Win32 `FindFirstFileExW` без блокировки интерфейса, с пропуском `.git`, `node_modules` и точек повторной обработки.
- **Импорт скиллов с GitHub** — загрузка по HTTPS-ссылке (`owner/repo`, `https://github.com/owner/repo`, `/tree/<branch>/<subpath>`, `/blob/.../SKILL.md`) через встроенный `WinHTTP` и распаковка через `miniz`.
- **Установка в популярные среды** — копирование всей папки скилла (`SKILL.md`, `scripts/`, `references/`, `resources/` и т.д.) в:
  - **Antigravity Desktop** (`~/.gemini/config/skills`)
  - **Codex** (`~/.codex/skills`)
  - **OpenCode** (`~/.config/opencode/skills`)
  - **Свой путь** — ручной ввод или выбор любой папки через системный диалог.
- **Просмотр и удаление** — предпросмотр содержимого `SKILL.md` и структуры файлов перед установкой, фильтр по названию и описанию, безопасное удаление с подтверждением.
- **Минимальное потребление ресурсов** — портативный статический EXE (~2 МБ), отсутствие сторонних DLL, событийно-ориентированный цикл рендеринга (~0% ЦП в простое).

---

## Безопасность

- **Никакого автозапуска скриптов:** файлы в `scripts/` (`.ps1`, `.bat`, `.sh`, `.py`, `.js` и др.) только отображаются с предупреждающим бейджем и копируются как пассивные файлы.
- **Защита распаковки ZIP:** проверка каждого пути в архиве до записи на диск (блокировка `..`, абсолютных путей, зарезервированных имён Windows `CON`/`NUL`/`PRN`, символических ссылок, ограничение на размер и число файлов).
- **Защита файловых операций:** проверка границ целевой директории при установке и удалении, отказ от работы с системными корнями, игнорирование симлинков и junction-точек (`FILE_ATTRIBUTE_REPARSE_POINT`).

---

## Сборка из исходников

Требуется только **w64devkit** (MinGW-w64 / GCC с поддержкой C++20 и `make`). Visual Studio, MSVC и CMake не требуются.

```powershell
# Добавьте bin из w64devkit в PATH
$env:PATH = "C:\path\to\w64devkit\bin;" + $env:PATH

# Сборка портативного SkillManager.exe
make -j4

# Запуск модульных тестов
make test
```

Результат сборки — автономный `SkillManager.exe`, не требующий установки и внешних библиотек.

---

## Структура проекта

```text
├── src/
│   ├── main.cpp            # Win32 + DirectX 11 окно, DPI, idle-цикл
│   ├── app.cpp / .hpp      # Логика приложения и интерфейс Material You
│   ├── ui_theme.cpp / .hpp # Тёмная палитра M3, шрифты Segoe UI / Consolas
│   ├── ui_icons.hpp        # Векторные иконки на ImDrawList
│   ├── skill_scanner.*     # Асинхронный рекурсивный поиск SKILL.md
│   ├── github_import.*     # WinHTTP-загрузка и безопасная распаковка ZIP
│   ├── skill_ops.*         # Парсинг YAML frontmatter, установка, удаление
│   └── path_safety.*       # Валидация путей, URL и архивов
├── tests/
│   └── test_main.cpp       # Модульные тесты парсинга, безопасности и операций
├── third_party/
│   ├── imgui/              # Dear ImGui v1.91.8 (Win32 + DX11)
│   └── miniz/              # miniz v3.0.2
├── .github/workflows/      # CI-сборка и тесты на Windows
└── Makefile
```

---

## Лицензия

[MIT](LICENSE)
