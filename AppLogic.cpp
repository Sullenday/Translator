#include "AppLogic.hpp"

#include "Translator.hpp"

#include <algorithm>
#include <cctype>
#include <stdexcept>
#include <utility>

namespace app_logic {

namespace {


std::string lowerExtension(const std::string &fileName) {
    const auto slash = fileName.find_last_of("/\\");
    const auto dot = fileName.find_last_of('.');
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash) || dot + 1 >= fileName.size()) {
        return {};
    }

    std::string ext = fileName.substr(dot);
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return ext;
}

bool isCppExtension(const std::string &ext) {
    return ext == ".cpp" || ext == ".h" || ext == ".hpp";
}

bool isBlank(const std::string &s) {
    for (char c : s) {
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n') {
            return false;
        }
    }
    return true;
}

} // анонимное пространство имён

Language languageFromUiText(const std::string &text) {
    if (text == "Python") {
        return Language::Python;
    }
    if (text == "C++") {
        return Language::Cpp;
    }
    throw std::runtime_error("Unknown language: " + text);
}

std::string uiTextFromLanguage(Language lang) {
    switch (lang) {
    case Language::Python:
        return "Python";
    case Language::Cpp:
        return "C++";
    }
    throw std::runtime_error("Unknown Language enum");
}

bool isSupportedPair(Language from, Language to) {
    return (from == Language::Python && to == Language::Cpp) || (from == Language::Cpp && to == Language::Python);
}


bool isSupportedInputFileName(const std::string &fileName) {
    const std::string ext = lowerExtension(fileName);
    return ext == ".py" || isCppExtension(ext);
}

bool isSupportedOutputFileName(Language targetLanguage, const std::string &fileName) {
    const std::string ext = lowerExtension(fileName);
    if (targetLanguage == Language::Python) {
        return ext == ".py";
    }
    if (targetLanguage == Language::Cpp) {
        return isCppExtension(ext);
    }
    return false;
}

std::string translate(Language from, Language to, const std::string &input) {
    if (!isSupportedPair(from, to)) {
        throw std::runtime_error("Неподдерживаемое направление трансляции");
    }
    if (isBlank(input)) {
        return {};
    }
    if (from == Language::Python && to == Language::Cpp) {
        return translator::translatePythonToCpp(input);
    }
    return translator::translateCppToPython(input);
}

void swapLikeTranslator(AppState &state) {
    std::swap(state.leftLanguage, state.rightLanguage);
    std::swap(state.leftText, state.rightText);
    state.rightText = translate(state.leftLanguage, state.rightLanguage, state.leftText);
}

} // пространство имён app_logic
