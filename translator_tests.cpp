#include "Translator.hpp"
#include "AppLogic.hpp"

#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace {

struct TestFailure {
    std::string name;
    std::string message;
};

void requireContains(const std::string &name, const std::string &haystack, const std::string &needle,
                     std::vector<TestFailure> &failures) {
    if (haystack.find(needle) == std::string::npos) {
        failures.push_back({name, "expected output to contain: " + needle + "\nactual:\n" + haystack});
    }
}

void requireNotContains(const std::string &name, const std::string &haystack, const std::string &needle,
                        std::vector<TestFailure> &failures) {
    if (haystack.find(needle) != std::string::npos) {
        failures.push_back({name, "expected output to NOT contain: " + needle + "\nactual:\n" + haystack});
    }
}

template <class Func>
auto runOrFail(const std::string &name, Func &&func, std::vector<TestFailure> &failures) -> decltype(func()) {
    try {
        return func();
    } catch (const std::exception &ex) {
        failures.push_back({name, std::string("unexpected exception: ") + ex.what()});
        return decltype(func()){};
    }
}

template <class Func>
void requireNoThrow(const std::string &name, Func &&func, std::vector<TestFailure> &failures) {
    try {
        (void)func();
    } catch (const std::exception &ex) {
        failures.push_back({name, std::string("unexpected exception: ") + ex.what()});
    }
}

template <class Func>
void requireThrow(const std::string &name, Func &&func, std::vector<TestFailure> &failures) {
    try {
        (void)func();
        failures.push_back({name, "expected exception but got none"});
    } catch (...) {
    }
}

} // анонимное пространство имён

int main() {
    std::vector<TestFailure> failures;

    // --- Python → C++ (парсинг/генерация) ---
    {
        const std::string name = "py_if_elif_else_chain";
        const std::string py = R"(if a:
    print(1)
elif b:
    print(2)
else:
    print(3)
)";
        const auto cpp = runOrFail(name, [&] { return translator::translatePythonToCpp(py); }, failures);
        requireContains(name, cpp, "if (a) {", failures);
        requireContains(name, cpp, "} else if (b) {", failures);
        requireContains(name, cpp, "} else {", failures);
        requireNotContains(name, cpp, "else {\n    if (", failures);
    }

    {
        const std::string name = "py_multiple_elifs";
        const std::string py = R"(if a:
    print(1)
elif b:
    print(2)
elif c:
    print(3)
else:
    print(4)
)";
        const auto cpp = runOrFail(name, [&] { return translator::translatePythonToCpp(py); }, failures);
        requireContains(name, cpp, "} else if (b) {", failures);
        requireContains(name, cpp, "} else if (c) {", failures);
        requireContains(name, cpp, "} else {", failures);
    }

    {
        const std::string name = "py_return_word_boundary";
        const std::string py = R"(def f():
    returnValue = 1
    return returnValue
)";
        const auto cpp = runOrFail(name, [&] { return translator::translatePythonToCpp(py); }, failures);
        requireNotContains(name, cpp, "struct Value", failures);
        requireContains(name, cpp, "auto f()", failures);
        requireContains(name, cpp, "int returnValue = 1;", failures);
        requireNotContains(name, cpp, "return Value = 1;", failures);
        requireContains(name, cpp, "return returnValue;", failures);
    }

    {
        const std::string name = "py_assignment_vs_equality";
        const std::string py = R"(x = a==b
a==b
)";
        const auto cpp = runOrFail(name, [&] { return translator::translatePythonToCpp(py); }, failures);
        requireContains(name, cpp, "int main()", failures);
        requireNotContains(name, cpp, "struct Value", failures);
        requireContains(name, cpp, "auto x = a==b;", failures);
        requireContains(name, cpp, "a==b;", failures);
        requireNotContains(name, cpp, "auto a = =b;", failures);
    }

    {
        const std::string name = "py_else_with_spaces";
        const std::string py = R"(if a:
    print(1)
else :
    print(2)
)";
        const auto cpp = runOrFail(name, [&] { return translator::translatePythonToCpp(py); }, failures);
        requireContains(name, cpp, "} else {", failures);
    }

    {
        const std::string name = "py_one_line_if_else";
        const std::string py = R"(if a: print(1)
else: print(2)
)";
        const auto cpp = runOrFail(name, [&] { return translator::translatePythonToCpp(py); }, failures);
        requireContains(name, cpp, "int main()", failures);
        requireContains(name, cpp, "if (a) {", failures);
        requireContains(name, cpp, "std::cout", failures);
        requireContains(name, cpp, "} else {", failures);
    }

    {
        const std::string name = "py_reassign_no_redeclare";
        const std::string py = R"(x = 1
x = 2
y = [1,2]
y = [3]
)";
        const auto cpp = runOrFail(name, [&] { return translator::translatePythonToCpp(py); }, failures);
        requireNotContains(name, cpp, "struct Value", failures);
        requireContains(name, cpp, "int x = 1;", failures);
        requireContains(name, cpp, "x = 2;", failures);
        requireContains(name, cpp, "std::vector<int> y = {1,2};", failures);
        requireContains(name, cpp, "y = {3};", failures);
    }

    {
        const std::string name = "py_function_and_call_in_main";
        const std::string py = R"(def hello(): print("TEXT")
hello()
)";
        const auto cpp = runOrFail(name, [&] { return translator::translatePythonToCpp(py); }, failures);
        requireContains(name, cpp, "void hello()", failures);
        requireContains(name, cpp, "int main()", failures);
        requireContains(name, cpp, "hello();", failures);
    }

    {
        const std::string name = "py_one_line_for_while_def";
        const std::string py = R"(def f(x: int, y=2, *args, **kwargs): return x + y
for i in range(3): print(i)
while True: break
)";
        const auto cpp = runOrFail(name, [&] { return translator::translatePythonToCpp(py); }, failures);
        requireContains(name, cpp, "Value f(", failures);
        requireContains(name, cpp, "Value x", failures);
        requireContains(name, cpp, "Value y", failures);
        requireContains(name, cpp, "Value args", failures);
        requireContains(name, cpp, "Value kwargs", failures);
        requireNotContains(name, cpp, "x: int", failures);
        requireNotContains(name, cpp, "y=2", failures);
        requireContains(name, cpp, "for (int i", failures);
        requireContains(name, cpp, "while (True)", failures);
        requireContains(name, cpp, "break;", failures);
    }

    {
        const std::string name = "py_inline_comment_stripped";
        const std::string py = R"(x = 1  # comment
print(x)  # another
)";
        const auto cpp = runOrFail(name, [&] { return translator::translatePythonToCpp(py); }, failures);
        requireNotContains(name, cpp, "struct Value", failures);
        requireContains(name, cpp, "int x = 1;", failures);
        requireNotContains(name, cpp, "comment", failures);
        requireNotContains(name, cpp, "another", failures);
    }

    {
        const std::string name = "py_print_multiple_args";
        const std::string py = R"(print("a", x, 2)
)";
        const auto cpp = runOrFail(name, [&] { return translator::translatePythonToCpp(py); }, failures);
        requireNotContains(name, cpp, "struct Value", failures);
        requireContains(name, cpp, "std::cout << py_to_string(\"a\") << \" \" << py_to_string(x) << \" \" << py_to_string(2) << std::endl;",
                        failures);
    }

    {
        const std::string name = "py_break_continue_pass";
        const std::string py = R"(def f():
    pass
    while True:
        break
    for i in range(3):
        continue
)";
        const auto cpp = runOrFail(name, [&] { return translator::translatePythonToCpp(py); }, failures);
        requireContains(name, cpp, "break;", failures);
        requireContains(name, cpp, "continue;", failures);
    }

    {
        const std::string name = "py_indent_must_be_multiple_of_4";
        const std::string py = "if a:\n  print(1)\n";
        requireThrow(name, [&] { return translator::translatePythonToCpp(py); }, failures);
    }

    {
        const std::string name = "py_tabs_are_rejected";
        const std::string py = "if a:\n\tprint(1)\n";
        requireThrow(name, [&] { return translator::translatePythonToCpp(py); }, failures);
    }


    {
        const std::string name = "py_comment_only_wrong_indent_is_ignored";
        const std::string py = "if a:\n  # comment-only line is not a block level change\n    print(1)\n";
        const auto cpp = runOrFail(name, [&] { return translator::translatePythonToCpp(py); }, failures);
        requireContains(name, cpp, "if (a) {", failures);
        requireContains(name, cpp, "std::cout", failures);
    }

    {
        const std::string name = "py_missing_block_body_rejected";
        const std::vector<std::string> inputs = {
            "if a:\n",
            "while a:\n",
            "for i in range(3):\n",
            "def f():\n",
            "if a:\n    # no executable body\nelse:\n    pass\n",
            "if a:\n    pass\nelse:\n    # no executable body\n",
        };
        for (std::size_t i = 0; i < inputs.size(); ++i) {
            requireThrow(name + "_" + std::to_string(i), [&] { return translator::translatePythonToCpp(inputs[i]); }, failures);
        }
    }

    {
        const std::string name = "py_list_comprehension_rejected";
        const std::string py = "x = [i for i in range(3)]\n";
        requireThrow(name, [&] { return translator::translatePythonToCpp(py); }, failures);
    }

    {
        const std::string name = "py_bool_ops_to_cpp";
        const std::string py = R"(if a and not b or c:
    print(1)
)";
        const auto cpp = runOrFail(name, [&] { return translator::translatePythonToCpp(py); }, failures);
        requireContains(name, cpp, "if (a && ! b || c) {", failures);
    }

    {
        const std::string name = "py_mixed_list_uses_value_only_where_needed";
        const std::string py = R"(a = 1
b = "string"
c = [1, 3.14]
d = [1, 3.14, "asdad"]
)";
        const auto cpp = runOrFail(name, [&] { return translator::translatePythonToCpp(py); }, failures);
        requireContains(name, cpp, "struct Value", failures);
        requireContains(name, cpp, "int a = 1;", failures);
        requireContains(name, cpp, "std::string b = \"string\";", failures);
        requireContains(name, cpp, "std::vector<double> c = {1, 3.14};", failures);
        requireContains(name, cpp, "List d = List{Value(1), Value(3.14), Value(\"asdad\")};", failures);
        requireNotContains(name, cpp, "Value a;", failures);
        requireNotContains(name, cpp, "Value b;", failures);
    }

    {
        const std::string name = "py_type_hints_and_specifiers";
        const std::string py = R"(# cpp: static inline
def add(a: int, b: int) -> int:
    return a + b
)";
        const auto cpp = runOrFail(name, [&] { return translator::translatePythonToCpp(py); }, failures);
        requireNotContains(name, cpp, "struct Value", failures);
        requireContains(name, cpp, "static inline int add(int a, int b)", failures);
        requireContains(name, cpp, "return a + b;", failures);
    }

    {
        const std::string name = "py_input_float_fstring_list_history";
        const std::string py = R"(history = []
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
)";
        const auto cpp = runOrFail(name, [&] { return translator::translatePythonToCpp(py); }, failures);
        requireContains(name, cpp, "py_input", failures);
        requireContains(name, cpp, "py_float", failures);
        requireContains(name, cpp, "history.push_back", failures);
        requireContains(name, cpp, "history.empty()", failures);
        requireContains(name, cpp, "py_to_string", failures);
    }

    // --- C++ → Python (парсинг/генерация) ---
    {
        const std::string name = "py_bank_menu_balance";
        const std::string py = R"(balance = 1000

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
)";
        const auto cpp = runOrFail(name, [&] { return translator::translatePythonToCpp(py); }, failures);
        requireNotContains(name, cpp, "struct Value", failures);
        requireContains(name, cpp, "_O_U16TEXT", failures);
        requireContains(name, cpp, "py_input", failures);
        requireContains(name, cpp, "py_float", failures);
        requireContains(name, cpp, "while (True)", failures);
        requireContains(name, cpp, "balance += amount;", failures);
        requireContains(name, cpp, "balance -= amount;", failures);
        requireContains(name, cpp, "double balance = 1000;", failures);
        requireNotContains(name, cpp, "int balance = 1000;", failures);
        requireNotContains(name, cpp, "choice == '1'", failures);
    }

    {
        const std::string name = "py_text_stats_split_len_in";
        const std::string py = R"(text = input("Введите текст: ")

symbols_count = 0
words_count = 0
vowels_count = 0

vowels = "aeiouаеёиоуыэюяAEIOUАЕЁИОУЫЭЮЯ"

# Подсчёт символов (без пробелов)
for ch in text:
    if ch != " ":
        symbols_count += 1

# Подсчёт слов
words = text.split()
words_count = len(words)

# Подсчёт гласных
for ch in text:
    if ch in vowels:
        vowels_count += 1

print("Символов (без пробелов):", symbols_count)
print("Слов:", words_count)
print("Гласных:", vowels_count)
)";
        const auto cpp = runOrFail(name, [&] { return translator::translatePythonToCpp(py); }, failures);
        requireNotContains(name, cpp, "struct Value", failures);
        requireContains(name, cpp, "_O_U16TEXT", failures);
        requireContains(name, cpp, "py_split", failures);
        requireContains(name, cpp, "py_len", failures);
        requireContains(name, cpp, "std::wstring::npos", failures);
        requireContains(name, cpp, "ch != L' '", failures);
        requireNotContains(name, cpp, "ch != L\" \"", failures);
    }

    {
        const std::string name = "py_crlf_blank_lines_and_string_comparisons";
        const std::string py =
            "history = []\r\n\r\nwhile True:\r\n    choice = input(\"x\")\r\n\r\n    if choice == \"1\":\r\n        op = "
            "input(\"op\")\r\n        if op == \"+\":\r\n            print(1)\r\n";
        const auto cpp = runOrFail(name, [&] { return translator::translatePythonToCpp(py); }, failures);
        requireContains(name, cpp, "if (choice == \"1\") {", failures);
        requireContains(name, cpp, "if (op == \"+\") {", failures);
        requireNotContains(name, cpp, "choice == '1'", failures);
        requireNotContains(name, cpp, "op == '+'", failures);
    }

    {
        const std::string name = "cpp_else_if_chain";
        const std::string cpp = R"(int f(int x) {
    if (x == 0) {
        std::cout << 0 << std::endl;
    } else if (x == 1) {
        std::cout << 1 << std::endl;
    } else {
        std::cout << 2 << std::endl;
    }
    return x;
}
)";
        const auto py = runOrFail(name, [&] { return translator::translateCppToPython(cpp); }, failures);
        requireContains(name, py, "if x == 0:", failures);
        requireContains(name, py, "elif x == 1:", failures);
        requireContains(name, py, "else:", failures);
    }

    {
        const std::string name = "cpp_bool_ops_to_python";
        const std::string cpp = R"(int main() {
    if (a && !b || c) {
        std::cout << 1 << std::endl;
    }
    return 0;
}
)";
        const auto py = runOrFail(name, [&] { return translator::translateCppToPython(cpp); }, failures);
        requireContains(name, py, "if a and not b or c:", failures);
    }

    {
        const std::string name = "cpp_cout_semicolon_not_in_print";
        const std::string cpp = R"(int main() {
    int a = 5;
    std::cout<<a;
    return 0;
}
)";
        const auto py = runOrFail(name, [&] { return translator::translateCppToPython(cpp); }, failures);
        requireContains(name, py, "print(a, end=\"\")", failures);
        requireNotContains(name, py, "print(a;)", failures);
    }

    {
        const std::string name = "cpp_menu_calculator_history";
        const std::string cpp = R"(#include <iostream>
#include <vector>
#include <string>

int main() {
    std::vector<std::string> history;

    while (true) {
        std::cout << "\n1 - Do\n";
        std::cout << "2 - Show\n";
        std::cout << "3 - Clear\n";
        std::cout << "4 - Exit\n";

        int choice;
        std::cout << "Choose: ";
        std::cin >> choice;

        if (choice == 1) {
            double a, b;
            char op;

            std::cout << "a: ";
            std::cin >> a;
            std::cout << "op: ";
            std::cin >> op;
            std::cout << "b: ";
            std::cin >> b;

            double result;
            bool error = false;

            if (op == '+') result = a + b;
            else if (op == '-') result = a - b;
            else if (op == '*') result = a * b;
            else if (op == '/') {
                if (b == 0) {
                    std::cout << "div0\n";
                    error = true;
                } else {
                    result = a / b;
                }
            } else {
                std::cout << "bad op\n";
                error = true;
            }

            if (!error) {
                std::string expr =
                    std::to_string(a) + " " + op + " " +
                    std::to_string(b) + " = " +
                    std::to_string(result);
                history.push_back(expr);
                std::cout << "result: " << result << "\n";
            }

        } else if (choice == 2) {
            if (history.empty()) {
                std::cout << "empty\n";
            } else {
                for (const std::string& s : history) {
                    std::cout << s << "\n";
                }
            }

        } else if (choice == 3) {
            history.clear();
            std::cout << "cleared\n";

        } else if (choice == 4) {
            break;

        } else {
            std::cout << "bad\n";
        }
    }

    return 0;
}
)";
        const auto py = runOrFail(name, [&] { return translator::translateCppToPython(cpp); }, failures);
        requireContains(name, py, "history = []", failures);
        requireContains(name, py, "choice = int(input())", failures);
        requireContains(name, py, "a = float(input())", failures);
        requireContains(name, py, "op = input().strip()", failures);
        requireContains(name, py, "history.append(expr)", failures);
        requireContains(name, py, "if not history:", failures);
        requireContains(name, py, "if op == '+'", failures);
        requireContains(name, py, "elif op == '-'", failures);
        requireContains(name, py, "str(a)", failures);
        requireNotContains(name, py, "std::cin", failures);
        requireNotContains(name, py, "std::vector", failures);
    }

    {
        const std::string name = "cpp_menu_bank_balance";
        const std::string cpp = R"(#include <iostream>

int main() {
    double balance = 1000;

    while (true) {
        std::cout << "\n1 - Bal\n";
        std::cout << "2 - Add\n";
        std::cout << "3 - Take\n";
        std::cout << "4 - Exit\n";

        int choice;
        std::cout << "Choose: ";
        std::cin >> choice;

        if (choice == 1) {
            std::cout << "Balance: " << balance << "\n";

        } else if (choice == 2) {
            double amount;
            std::cout << "Amount: ";
            std::cin >> amount;

            if (amount > 0) {
                balance += amount;
                std::cout << "ok\n";
            } else {
                std::cout << "bad\n";
            }

        } else if (choice == 3) {
            double amount;
            std::cout << "Take: ";
            std::cin >> amount;

            if (amount <= 0) {
                std::cout << "bad\n";
            } else if (amount > balance) {
                std::cout << "no money\n";
            } else {
                balance -= amount;
                std::cout << "taken\n";
            }

        } else if (choice == 4) {
            break;

        } else {
            std::cout << "bad\n";
        }
    }

    return 0;
}
)";
        const auto py = runOrFail(name, [&] { return translator::translateCppToPython(cpp); }, failures);
        requireContains(name, py, "balance = 1000", failures);
        requireContains(name, py, "choice = int(input())", failures);
        requireContains(name, py, "amount = float(input())", failures);
        requireContains(name, py, "balance += amount", failures);
        requireContains(name, py, "balance -= amount", failures);
        requireNotContains(name, py, "std::cin", failures);
        requireNotContains(name, py, "double amount", failures);
    }

    {
        const std::string name = "cpp_text_stats_getline_find_stringstream";
        const std::string cpp = R"(#include <iostream>
#include <string>
#include <sstream>

int main() {
    std::string text;
    std::cout << "Enter text: ";
    std::getline(std::cin, text);

    int symbols_count = 0;
    int words_count = 0;
    int vowels_count = 0;

    std::string vowels =
        "aeiouAEIOU"
        "aeiou";

    for (char c : text) {
        if (c != ' ') {
            symbols_count++;
        }
        if (vowels.find(c) != std::string::npos) {
            vowels_count++;
        }
    }

    std::stringstream ss(text);
    std::string word;
    while (ss >> word) {
        words_count++;
    }

    std::cout << "Symbols: " << symbols_count << "\n";
    std::cout << "Words: " << words_count << "\n";
    std::cout << "Vowels: " << vowels_count << "\n";

    return 0;
}
)";
        const auto py = runOrFail(name, [&] { return translator::translateCppToPython(cpp); }, failures);
        requireContains(name, py, "print(\"Enter text: \", end=\"\")", failures);
        requireContains(name, py, "text = input()", failures);
        requireContains(name, py, "for c in text:", failures);
        requireContains(name, py, "if c != ' ':", failures);
        requireContains(name, py, "if c in vowels:", failures);
        requireContains(name, py, "symbols_count += 1", failures);
        requireContains(name, py, "vowels_count += 1", failures);
        requireContains(name, py, "for word in text.split():", failures);
        requireContains(name, py, "words_count += 1", failures);
        requireNotContains(name, py, "std::getline", failures);
        requireNotContains(name, py, "std::stringstream", failures);
        requireNotContains(name, py, "std::string", failures);
    }

    {
        const std::string name = "cpp_function_with_specifiers_is_parsed";
        const std::string cpp = R"(static inline int f(int x) {
    return x;
}
)";
        const auto py = runOrFail(name, [&] { return translator::translateCppToPython(cpp); }, failures);
        requireContains(name, py, "def f(x):", failures);
        requireContains(name, py, "return x", failures);
    }

    {
        const std::string name = "cpp_empty_function_body_pass";
        const std::string cpp = R"(void f() {
}
)";
        const auto py = runOrFail(name, [&] { return translator::translateCppToPython(cpp); }, failures);
        requireContains(name, py, "def f():", failures);
        requireContains(name, py, "pass", failures);
    }

    {
        const std::string name = "cpp_empty_if_body_pass";
        const std::string cpp = R"(int main() {
    if (a) {
    }
    return 0;
}
)";
        const auto py = runOrFail(name, [&] { return translator::translateCppToPython(cpp); }, failures);
        requireContains(name, py, "if a:", failures);
        requireContains(name, py, "pass", failures);
    }

    {
        const std::string name = "cpp_params_pointer_reference_names";
        const std::string cpp = R"(void f(const int *p, std::string& s, int&& r) {
    return;
}
)";
        const auto py = runOrFail(name, [&] { return translator::translateCppToPython(cpp); }, failures);
        requireContains(name, py, "def f(p, s, r):", failures);
        requireNotContains(name, py, "*p", failures);
        requireNotContains(name, py, "&s", failures);
        requireNotContains(name, py, "&&r", failures);
    }

    {
        const std::string name = "cpp_params_missing_names";
        const std::string cpp = R"(void f(int, const std::string&) {
    return;
}
)";
        const auto py = runOrFail(name, [&] { return translator::translateCppToPython(cpp); }, failures);
        requireContains(name, py, "def f(arg0, arg1):", failures);
        requireNotContains(name, py, "def f(int", failures);
    }

    {
        const std::string name = "cpp_expr_semicolon_stripped_in_python";
        const std::string cpp = R"(void g() {
    foo();
    x++;
}
)";
        const auto py = runOrFail(name, [&] { return translator::translateCppToPython(cpp); }, failures);
        requireContains(name, py, "foo()", failures);
        requireContains(name, py, "x += 1", failures);
        requireNotContains(name, py, "foo();", failures);
    }

    {
        const std::string name = "cpp_inline_comment_stripped";
        const std::string cpp = R"(void g() {
    int x = 1; // коммент
    x = x + 1; // ещё
}
)";
        const auto py = runOrFail(name, [&] { return translator::translateCppToPython(cpp); }, failures);
        requireContains(name, py, "x = 1", failures);
        requireNotContains(name, py, "//", failures);
    }

    {
        const std::string name = "cpp_line_comment_in_string";
        const std::string cpp = R"(void g() {
    std::cout << "http://example" << std::endl;
}
)";
        const auto py = runOrFail(name, [&] { return translator::translateCppToPython(cpp); }, failures);
        requireContains(name, py, "print(\"http://example\")", failures);
    }

    {
        const std::string name = "cpp_cout_chain_to_print_args";
        const std::string cpp = R"(void g() {
    std::cout << "a" << x << std::endl;
}
)";
        const auto py = runOrFail(name, [&] { return translator::translateCppToPython(cpp); }, failures);
        requireContains(name, py, "print(\"a\", x)", failures);
    }

    {
        const std::string name = "cpp_for_empty_parts";
        const std::string cpp = R"(void g() {
    for (;;) {
        foo();
    }
}
)";
        const auto py = runOrFail(name, [&] { return translator::translateCppToPython(cpp); }, failures);
        requireContains(name, py, "while True:", failures);
        requireContains(name, py, "foo()", failures);
    }

    {
        const std::string name = "cpp_for_classic_fallback_to_while";
        const std::string cpp = R"(void g() {
    for (int i = 0; i < 3; i++) {
        foo();
    }
}
)";
        const auto py = runOrFail(name, [&] { return translator::translateCppToPython(cpp); }, failures);
        requireContains(name, py, "i = 0", failures);
        requireContains(name, py, "while i < 3:", failures);
        requireContains(name, py, "i += 1", failures);
    }

    {
        const std::string name = "cpp_vector_nested_templates";
        const std::string cpp = R"(void g() {
    std::vector<std::vector<int>> v = {{1}, {2}};
}
)";
        requireNoThrow(name, [&] { return translator::translateCppToPython(cpp); }, failures);
    }

    {
        const std::string name = "cpp_break_continue";
        const std::string cpp = R"(void g() {
    while (true) {
        break;
    }
    for (int i = 0; i < 3; ++i) {
        continue;
    }
}
)";
        const auto py = runOrFail(name, [&] { return translator::translateCppToPython(cpp); }, failures);
        requireContains(name, py, "break", failures);
        requireContains(name, py, "continue", failures);
    }

    // --- Поведение приложения (переключение как в переводчике) ---
    {
        const std::string name = "app_swap_like_translator";
        app_logic::AppState state;
        state.leftLanguage = app_logic::Language::Python;
        state.rightLanguage = app_logic::Language::Cpp;
        state.leftText = R"(print(1)
)";
        state.rightText = app_logic::translate(state.leftLanguage, state.rightLanguage, state.leftText);

        app_logic::swapLikeTranslator(state);

        if (!(state.leftLanguage == app_logic::Language::Cpp && state.rightLanguage == app_logic::Language::Python)) {
            failures.push_back({name, "expected languages to be swapped"});
        }
        requireContains(name, state.leftText, "std::cout", failures);
        requireContains(name, state.rightText, "print(1)", failures);
    }

    {
        const std::string name = "app_swap_empty_does_not_generate_boilerplate";
        app_logic::AppState state;
        state.leftLanguage = app_logic::Language::Python;
        state.rightLanguage = app_logic::Language::Cpp;
        state.leftText = "";
        state.rightText = "";

        app_logic::swapLikeTranslator(state);
        app_logic::swapLikeTranslator(state);
        app_logic::swapLikeTranslator(state);

        if (!state.leftText.empty() || !state.rightText.empty()) {
            failures.push_back({name, "expected both texts to stay empty after repeated swaps"});
        }
    }


    {
        const std::string name = "app_file_extension_validation";
        if (!app_logic::isSupportedInputFileName("source.py") || !app_logic::isSupportedInputFileName("source.CPP") ||
            !app_logic::isSupportedInputFileName("header.hpp") || app_logic::isSupportedInputFileName("notes.txt")) {
            failures.push_back({name, "input file extension validation failed"});
        }
        if (!app_logic::isSupportedOutputFileName(app_logic::Language::Python, "out.py") ||
            app_logic::isSupportedOutputFileName(app_logic::Language::Python, "out.cpp") ||
            !app_logic::isSupportedOutputFileName(app_logic::Language::Cpp, "out.cpp") ||
            !app_logic::isSupportedOutputFileName(app_logic::Language::Cpp, "out.h") ||
            app_logic::isSupportedOutputFileName(app_logic::Language::Cpp, "out.txt")) {
            failures.push_back({name, "output file extension validation failed"});
        }
    }

    {
        const std::string name = "app_unsupported_pair_rejected";
        requireThrow(name, [] { return app_logic::translate(app_logic::Language::Python, app_logic::Language::Python, "print(1)\n"); }, failures);
    }

    // --- Дымовые тесты (пакетно) ---
    {
        const std::string name = "smoke_python_to_cpp_many";
        const std::vector<std::string> inputs = {
            "x = [1,2,3]\n",
            "x = []\n",
            "if True:\n    pass\n",
            "for i in range(5):\n    print(i)\n",
            "for item in items:\n    print(item)\n",
            "while x < 10:\n    x = x + 1\n",
            "def add(a,b):\n    return a+b\n",
            "print(1)\n",
            "print(1,2,3)\n",
        };
        for (std::size_t i = 0; i < inputs.size(); ++i) {
            requireNoThrow(name + "_" + std::to_string(i), [&] { return translator::translatePythonToCpp(inputs[i]); },
                           failures);
        }
    }

    // --- Объёмные сквозные примеры (Python → C++) ---
    {
        const std::string name = "py_large_dynamic_typing_program";
        const std::string py = R"(a = "a"
print(a)
a = 1
a = a + a
print(a)

b = [1,2,3]
print(b)
b = [3]
print(b)

def twice(x): return x + x
print(twice(5))
)";
        const auto cpp = runOrFail(name, [&] { return translator::translatePythonToCpp(py); }, failures);
        requireContains(name, cpp, "struct Value", failures);
        requireContains(name, cpp, "int main()", failures);
        requireContains(name, cpp, "Value a;", failures);
        requireContains(name, cpp, "a = Value(\"a\");", failures);
        requireContains(name, cpp, "a = Value(1);", failures);
        requireContains(name, cpp, "a = a + a;", failures);
        requireContains(name, cpp, "b = List{Value(1), Value(2), Value(3)};", failures);
        requireContains(name, cpp, "b = List{Value(3)};", failures);
        requireContains(name, cpp, "Value twice(Value x)", failures);
        requireContains(name, cpp, "std::cout", failures);
    }

    {
        const std::string name = "py_large_functions_if_elif_else_lists";
        const std::string py = R"(def classify(x):
    if x == 0:
        return "zero"
    elif x == 1:
        return "one"
    else:
        return "many"

def repeat_text(t):
    return t + t

nums = [0, 1, 2, 3]
print(nums)
print(classify(0))
print(classify(2))
print(repeat_text("hi"))
)";
        const auto cpp = runOrFail(name, [&] { return translator::translatePythonToCpp(py); }, failures);
        requireNotContains(name, cpp, "struct Value", failures);
        requireContains(name, cpp, "std::string classify(", failures);
        requireContains(name, cpp, "} else if (x == 1)", failures);
        requireContains(name, cpp, "return \"zero\";", failures);
        requireContains(name, cpp, "return \"many\";", failures);
        requireContains(name, cpp, "auto repeat_text(", failures);
        requireContains(name, cpp, "t + t", failures);
        requireContains(name, cpp, "std::vector<int> nums = {0, 1, 2, 3};", failures);
        requireContains(name, cpp, "std::cout << py_to_string(nums) << std::endl;", failures);
    }

    {
        const std::string name = "py_large_nested_control_flow";
        const std::string py = R"(total = 0
for i in range(5):
    if i == 2:
        continue
    if i == 4:
        break
    total = total + i
print(total)

def add(a, b):
    return a + b

print(add(10, 20))
)";
        const auto cpp = runOrFail(name, [&] { return translator::translatePythonToCpp(py); }, failures);
        requireNotContains(name, cpp, "struct Value", failures);
        requireContains(name, cpp, "int total = 0;", failures);
        requireContains(name, cpp, "for (int i = 0; i < 5; ++i)", failures);
        requireContains(name, cpp, "if (i == 2)", failures);
        requireContains(name, cpp, "continue;", failures);
        requireContains(name, cpp, "if (i == 4)", failures);
        requireContains(name, cpp, "break;", failures);
        requireContains(name, cpp, "total = total + i;", failures);
        requireContains(name, cpp, "auto add(", failures);
        requireContains(name, cpp, "return a + b;", failures);
    }

    {
        const std::string name = "py_function_template_for_mixed_calls";
        const std::string py = R"(def add(x, y):
    return x + y

print(add(1, 2))
print(add("a", "b"))
)";
        const auto cpp = runOrFail(name, [&] { return translator::translatePythonToCpp(py); }, failures);
        requireNotContains(name, cpp, "struct Value", failures);
        requireContains(name, cpp, "template <typename T0, typename T1>", failures);
        requireContains(name, cpp, "auto add(T0 x, T1 y)", failures);
        requireContains(name, cpp, "return x + y;", failures);
    }

    {
        const std::string name = "py_dynamic_needed_mixed_return_types";
        const std::string py = R"(def f(x):
    if x == 0:
        return 1
    else:
        return "a"

print(f(0))
)";
        const auto cpp = runOrFail(name, [&] { return translator::translatePythonToCpp(py); }, failures);
        requireContains(name, cpp, "struct Value", failures);
        requireContains(name, cpp, "Value f(Value x)", failures);
    }

    {
        const std::string name = "smoke_cpp_to_python_many";
        const std::vector<std::string> inputs = {
            "void f(){ return; }\n",
            "int f(){ return 1; }\n",
            "void g(){ if (a) { foo(); } }\n",
            "void h(){ while (a) { foo(); } }\n",
            "void k(){ for (int i=0; i<2; ++i) { foo(); } }\n",
            "void m(){ for (auto x : xs) { foo(); } }\n",
            "void p(){ std::cout << 1 << std::endl; }\n",
        };
        for (std::size_t i = 0; i < inputs.size(); ++i) {
            requireNoThrow(name + "_" + std::to_string(i), [&] { return translator::translateCppToPython(inputs[i]); },
                           failures);
        }
    }

    // --- Объёмные сквозные примеры (C++ → Python) ---
    {
        const std::string name = "cpp_large_mixed_constructs";
        const std::string cpp = R"(int f(int x) {
    if (x == 0) {
        std::cout << "zero" << std::endl;
    } else if (x == 1) {
        std::cout << "one" << std::endl;
    } else {
        std::cout << "many" << std::endl;
    }

    for (int i = 0; i < 3; i++) {
        std::cout << i << std::endl;
        if (i == 1) {
            continue;
        }
    }

    for (auto v : xs) {
        std::cout << v << std::endl;
    }

    while (true) {
        break;
    }

    return x;
}
)";
        const auto py = runOrFail(name, [&] { return translator::translateCppToPython(cpp); }, failures);
        requireContains(name, py, "def f(x):", failures);
        requireContains(name, py, "if x == 0:", failures);
        requireContains(name, py, "elif x == 1:", failures);
        requireContains(name, py, "else:", failures);
        requireContains(name, py, "while i < 3:", failures); // классический for сейчас понижается до while
        requireContains(name, py, "i += 1", failures);
        requireContains(name, py, "for v in xs:", failures);
        requireContains(name, py, "while True:", failures);
        requireContains(name, py, "break", failures);
        requireContains(name, py, "return x", failures);
    }

    if (!failures.empty()) {
        std::cerr << "FAILED: " << failures.size() << " test(s)\n";
        for (const auto &f : failures) {
            std::cerr << "== " << f.name << " ==\n" << f.message << "\n\n";
        }
        return EXIT_FAILURE;
    }

    std::cout << "OK\n";
    return EXIT_SUCCESS;
}
