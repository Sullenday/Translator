#ifndef APPLOGIC_HPP
#define APPLOGIC_HPP

#include <string>

namespace app_logic {

enum class Language { Python, Cpp };

struct AppState {
    Language leftLanguage = Language::Python;
    Language rightLanguage = Language::Cpp;
    std::string leftText;
    std::string rightText;
};

Language languageFromUiText(const std::string &text);
std::string uiTextFromLanguage(Language lang);

bool isSupportedPair(Language from, Language to);
bool isSupportedInputFileName(const std::string &fileName);
bool isSupportedOutputFileName(Language targetLanguage, const std::string &fileName);
std::string translate(Language from, Language to, const std::string &input);

// Переключение "как в переводчике":
// - меняем местами языки слева/справа
// - меняем местами тексты слева/справа
// - пересчитываем перевод из нового "слева" в новое "справа"
void swapLikeTranslator(AppState &state);

} // пространство имён app_logic

#endif // APPLOGIC_HPP
