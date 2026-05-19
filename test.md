# Тест-кейсы транслятора

Ниже — набор проверок для `translator_tests.cpp` и ручных проверок. Все тесты сгруппированы по направлению трансляции.

## Python -> C++ (базовые)

| Тест | Вход (Python) | Ожидаемое (C++) |
|---|---|---|
| `py_if_elif_else_chain` | `if/elif/else` | `if (...) { ... } else if (...) { ... } else { ... }` |
| `py_multiple_elifs` | несколько `elif` | последовательные `} else if (...) {` |
| `py_return_word_boundary` | `returnValue` и `return returnValue` | не ломать `returnValue` на `return` |
| `py_assignment_vs_equality` | `x = a==b` и отдельное `a==b` | `auto x = a==b;` и отдельная строка `a==b;` |
| `py_one_line_if_else` | `if a: print(1)` | однострочный блок в `{ ... }` |
| `py_break_continue_pass` | `pass/break/continue` | `/*empty*/`, `break;`, `continue;` |
| `py_inline_comment_stripped` | inline `# comment` | комментарии удалены из выражения |
| `py_print_multiple_args` | `print("a", x, 2)` | `std::cout << ... << std::endl;` |

## Python -> C++ (расширенные)

| Тест | Вход (Python) | Ожидаемое (C++) |
|---|---|---|
| `py_tabs_are_rejected` | таб в отступе | ошибка парсинга |
| `py_indent_must_be_multiple_of_4` | отступ не кратен 4 | ошибка парсинга |
| `py_list_comprehension_rejected` | `[i for i in range(3)]` | ошибка: list comprehension не поддержан |
| `py_bool_ops_to_cpp` | `and/or/not` | `&&/||/!` вне строк |
| `py_type_hints_and_specifiers` | `# cpp: static inline` + `a: int` + `-> int` | `static inline int f(int a)` |
| `py_in_string` | `if ch in vowels:` | `vowels.find(ch) != ...::npos` |
| `py_not_in_string` | `if ch not in vowels:` | `!(vowels.find(...))` |
| `py_in_list_var` | `if x in nums:` | `std::find(nums.begin(), nums.end(), x) != nums.end()` |
| `py_split_len` | `words = text.split(); n = len(words)` | `py_split(...)`, `py_len(...)` |
| `py_unicode_triggers_wstring` | строка с русским | `std::wstring`, `std::wcout`, `_setmode(...)` |
| `py_char_literal_widen` | `if ch != " ":` при Unicode | `if (ch != L' ')` |

## C++ -> Python

| Тест | Вход (C++) | Ожидаемое (Python) |
|---|---|---|
| `cpp_else_if_chain` | `if/else if/else` | `if/elif/else` |
| `cpp_params_pointer_reference_names` | `const int *p, std::string& s` | `def f(p, s):` |
| `cpp_params_missing_names` | параметры без имён | `arg0`, `arg1`, ... |
| `cpp_expr_semicolon_stripped_in_python` | `foo(); x++;` | `foo()` и `x += 1` |
| `cpp_inline_comment_stripped` | `// comment` | комментарий убран |
| `cpp_cout_chain_to_print_args` | `std::cout << "a" << x << std::endl;` | `print("a", x)` |
| `cpp_cout_semicolon_not_in_print` | `std::cout<<a;` | `print(a, end="")` |
| `cpp_for_empty_parts` | `for (;;)` | `while True:` |
| `cpp_for_classic_fallback_to_while` | `for (int i=0; i<3; i++)` | `i=0` + `while i < 3:` + `i += 1` |
| `cpp_bool_ops_to_python` | `a && !b || c` | `a and not b or c` |
| `cpp_function_with_specifiers_is_parsed` | `static inline int f(...)` | `def f(...):` |
| `cpp_empty_function_body_pass` | пустая функция | `pass` внутри |
| `cpp_empty_if_body_pass` | пустой `if` | `pass` внутри |
| `cpp_menu_calculator_history` | меню-калькулятор с историей | `input()`, `history = []`, `append`, `if not history`, `std::to_string` -> `str` |
| `cpp_menu_bank_balance` | меню-банк (баланс/пополнение/снятие) | `choice = int(input())`, `amount = float(input())`, корректные `elif` |
| `cpp_text_stats_getline_find_stringstream` | `getline` + `find` + `stringstream >> word` | `text = input()`, `if c in vowels`, `for word in text.split()` |

## End-to-end (объёмные)

| Тест | Вход | Ожидаемое |
|---|---|---|
| `py_bank_menu_balance` | меню банкомата (баланс/пополнение/снятие) | `py_input`, `py_float`, `while True`, Unicode-режим, корректные сравнения со строками |
| `py_text_stats_split_len_in` | подсчёт символов/слов/гласных | `py_split`, `py_len`, `in`/`not in`, Unicode-режим |
| `py_calc_history` | калькулятор с историей | `py_input`, `py_float`, `history.push_back`, `history.clear`, `history.empty()` |
| `py_large_dynamic_typing_program` | смена типов в переменной | `Value` там, где нужно |
| `cpp_large_mixed_constructs` | C++ с if/for/print/return | корректный Python с `print` |

## Полные примеры (для ручного прогона)

### `py_bank_menu_balance`
```python
balance = 1000

while True:
    print("\n1 - Проверить баланс")
    print("2 - Пополнить счёт")
    print("3 - Снять деньги")
    print("4 - Выход")

    choice = input("Выберите действие: ")

    if choice == "1":
        print("Баланс:", balance)

    elif choice == "2":
        amount = float(input("Введите сумму пополнения: "))
        if amount > 0:
            balance += amount
            print("Счёт пополнен")
        else:
            print("Некорректная сумма")

    elif choice == "3":
        amount = float(input("Введите сумму снятия: "))
        if amount <= 0:
            print("Некорректная сумма")
        elif amount > balance:
            print("Недостаточно средств")
        else:
            balance -= amount
            print("Деньги сняты")

    elif choice == "4":
        break

    else:
        print("Неверный выбор")
```

### `py_text_stats_split_len_in`
```python
text = input("Введите текст: ")

symbols_count = 0
words_count = 0
vowels_count = 0

vowels = "aeiouаеёиоуыэюяAEIOUАЕЁИОУЫЭЮЯ"

for ch in text:
    if ch != " ":
        symbols_count += 1

words = text.split()
words_count = len(words)

for ch in text:
    if ch in vowels:
        vowels_count += 1

print("Символов (без пробелов):", symbols_count)
print("Слов:", words_count)
print("Гласных:", vowels_count)
```

### `py_calc_history`
```python
history = []

while True:
    choice = input("Choose action: ")
    if choice == "1":
        a = float(input("Enter first: "))
        op = input("Op: ")
        b = float(input("Enter second: "))
        result = a + b
        expression = f"{a} {op} {b} = {result}"
        history.append(expression)
    elif choice == "2":
        if not history:
            print("Empty")
    elif choice == "3":
        history.clear()
    elif choice == "4":
        break
```
