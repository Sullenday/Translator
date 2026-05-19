# Translatorr (Python ↔ C++)

Translatorr — учебное приложение‑транслятор, которое переводит **подмножество** Python в C++ и обратно.  
В проекте есть:

- GUI на Qt Widgets (две панели “ввод/результат” + переключение направления)
- библиотека трансляции (`Translator.hpp/.cpp`)
- тесты (`translator_tests.cpp`) и список кейсов (`test.md`)

## Структура проекта

- `Translator.hpp`, `Translator.cpp` — парсинг (в AST) и генерация кода.
- `AppLogic.hpp`, `AppLogic.cpp` — логика приложения (перевод, “поменять языки местами” и т.п.).
- `main.cpp`, `mainwindow.*` — GUI (Qt Widgets).
- `translator_tests.cpp` — юнит‑тесты транслятора и логики приложения.
- `test.md` — таблицы тест‑кейсов + несколько полных примеров.

## Сборка и запуск

### Требования

- CMake 3.16+
- Компилятор C++17 (MSVC или MinGW64/MSYS2)
- Qt5/Qt6 (только если собираешь GUI)

### Тесты (без GUI)

```bash
cmake -S . -B build_test -DTRANSLATOR_BUILD_GUI=OFF
cmake --build build_test
ctest --test-dir build_test --output-on-failure
```

### GUI

```bash
cmake -S . -B build -DTRANSLATOR_BUILD_GUI=ON
cmake --build build
```

Запуск: `build/Translator.exe` (имя может отличаться в зависимости от генератора/IDE).

## Как работает трансляция

Трансляция идёт через простой AST (`translator::Node`):

1) Парсер читает исходник построчно и строит список узлов (`parsePython` или `parseCpp`).  
2) Генератор обходит AST и собирает текст результата (`generateCpp` или `generatePython`).

### Python → C++

Парсер Python основан на отступах:

- отступ — **только 4 пробела**, табы в отступах запрещены (иначе блоки легко “ломаются”)
- поддерживаются основные конструкции: `if/elif/else`, `while`, `for` (`range(...)` и `for x in items`), `def`, `return`,
  `break/continue/pass`, `print(...)`, `input(...)`, присваивания, списки (`[...]`)
- `and/or/not` в выражениях переводятся в `&&/||/!` (вне строковых литералов)
- list comprehension (`[i for i in ...]`) специально запрещён: вместо генерации мусора выдаётся ошибка

Генерация C++ идёт в двух режимах:

- **static** — когда типы можно вывести безопасно (например, `int`, `double`, `std::string`, `std::vector<...>`)
- **dynamic (Value/List)** — включается, когда типы “плавают” (например, переменная была строкой, потом числом), либо когда
  функция не возвращает значение на всех путях

Хелперы (`py_input`, `py_split`, `py_len`, `py_to_string` и т.д.) добавляются **только если они реально нужны** по коду.

### C++ → Python

Парсер C++ тоже “best‑effort”, он не полноценный clang:

- поддерживаются блоки `{ ... }`, `if/else if/else`, `while`, `for` (classic и range‑based), `return`, `break/continue`
- поддерживаются `else if`/`if` в одну строку вида `if (cond) stmt;`
- многострочные выражения и присваивания склеиваются в “логические строки” (например, `std::string x =` + продолжение на следующих строках)

При генерации Python дополнительно делаются практичные преобразования:

- `std::cout << ...` → `print(...)`
  - если в конце **нет** `std::endl`/`\n`, печать идёт как `print(..., end="")` (для корректных “prompt”‑сообщений)
- `std::cin >> x` → `x = int(input()) / float(input()) / input()` (по известному типу `x`)
- `std::getline(std::cin, s)` → `s = input()`
- `v.push_back(x)` → `v.append(x)`
- `v.empty()` → `not v`
- `s.find(ch) != std::string::npos` → `ch in s`
- `std::to_string(x)` → `str(x)`
- `x++/++x` → `x += 1`, `x--/--x` → `x -= 1`
- `std::stringstream ss(text); while (ss >> word) { ... }` → `for word in text.split(): ...`

## Unicode (Visual Studio / русские строки)

Если в Python‑коде встречаются не‑ASCII строки, генератор C++ может переключиться в wide‑режим:

- `std::string` → `std::wstring`
- `std::cout/std::cin` → `std::wcout/std::wcin`
- строки/символы → `L"..."`, `L' '`

Для консоли Visual Studio добавляется настройка режима ввода/вывода:

```cpp
_setmode(_fileno(stdout), _O_U16TEXT);
_setmode(_fileno(stdin), _O_U16TEXT);
```

и подключения `<io.h>` + `<fcntl.h>`.

## Ограничения

Это не полноценный компилятор и не покрывает весь Python/C++:

- нет поддержки классов/наследования (можно добавить отдельным шагом)
- часть конструкций переводится приблизительно или не поддерживается (в таких случаях лучше ловить ошибку на парсинге)

## Тесты

- Автотесты: `translator_tests.cpp`
- Список кейсов и примеры: `test.md`

Запуск тестов:

```bash
cmake -S . -B build_test -DTRANSLATOR_BUILD_GUI=OFF
cmake --build build_test
ctest --test-dir build_test --output-on-failure
```
