#include "Translator.hpp"
#include "AppLogic.hpp"

#include <cstdlib>
#include <exception>
#include <iostream>
#include <sstream>
#include <string>

static std::string readAllStdin() {
    std::ostringstream ss;
    ss << std::cin.rdbuf();
    return ss.str();
}

static void printAppState(const app_logic::AppState &state) {
    std::cout << "leftLanguage: " << app_logic::uiTextFromLanguage(state.leftLanguage) << "\n";
    std::cout << "rightLanguage: " << app_logic::uiTextFromLanguage(state.rightLanguage) << "\n";
    std::cout << "leftText:\n" << state.leftText << "\n";
    std::cout << "rightText:\n" << state.rightText << "\n";
}

static int runAppTest(const std::string &name) {
    if (name == "app_swap_like_translator") {
        app_logic::AppState state;
        state.leftLanguage = app_logic::Language::Python;
        state.rightLanguage = app_logic::Language::Cpp;
        state.leftText = "print(1)\n";
        state.rightText = app_logic::translate(state.leftLanguage, state.rightLanguage, state.leftText);
        app_logic::swapLikeTranslator(state);
        printAppState(state);
        return EXIT_SUCCESS;
    }

    if (name == "app_swap_empty_does_not_generate_boilerplate") {
        app_logic::AppState state;
        state.leftLanguage = app_logic::Language::Python;
        state.rightLanguage = app_logic::Language::Cpp;
        state.leftText.clear();
        state.rightText.clear();

        app_logic::swapLikeTranslator(state);
        app_logic::swapLikeTranslator(state);
        app_logic::swapLikeTranslator(state);

        printAppState(state);
        return EXIT_SUCCESS;
    }

    std::cerr << "Unknown app test: " << name << "\n";
    return EXIT_FAILURE;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        std::cerr << "Usage: translator_cli.exe <py2cpp|cpp2py|app>\n";
        return EXIT_FAILURE;
    }

    const std::string mode = argv[1];

    try {
        if (mode == "py2cpp") {
            const std::string input = readAllStdin();
            std::cout << translator::translatePythonToCpp(input);
            return EXIT_SUCCESS;
        }
        if (mode == "cpp2py") {
            const std::string input = readAllStdin();
            std::cout << translator::translateCppToPython(input);
            return EXIT_SUCCESS;
        }
        if (mode == "app") {
            if (argc < 3) {
                std::cerr << "Usage: translator_cli.exe app <app_test_name>\n";
                return EXIT_FAILURE;
            }
            return runAppTest(argv[2]);
        }

        std::cerr << "Unknown mode: " << mode << "\n";
        return EXIT_FAILURE;
    } catch (const std::exception &ex) {
        std::cerr << ex.what() << "\n";
        return EXIT_FAILURE;
    }
}
