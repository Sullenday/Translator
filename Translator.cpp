#include "Translator.hpp"

#include <algorithm>
#include <cctype>
#include <functional>
#include <regex>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
#include <variant>

namespace translator {

std::vector<std::string> splitLines(const std::string &text) {
    std::vector<std::string> lines;
    std::stringstream ss(text);
    std::string line;
    while (std::getline(ss, line)) {
        lines.push_back(line);
    }
    return lines;
}

std::string trim(const std::string &text) {
    const auto start = text.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) {
        return "";
    }
    const auto end = text.find_last_not_of(" \t\r\n");
    return text.substr(start, end - start + 1);
}

namespace {

std::string stripPythonComment(const std::string &line) {
    bool inSingle = false;
    bool inDouble = false;
    bool escaped = false;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (escaped) {
            escaped = false;
            continue;
        }
        if (c == '\\') {
            escaped = true;
            continue;
        }
        if (!inDouble && c == '\'') {
            inSingle = !inSingle;
            continue;
        }
        if (!inSingle && c == '"') {
            inDouble = !inDouble;
            continue;
        }
        if (!inSingle && !inDouble && c == '#') {
            return trim(line.substr(0, i));
        }
    }
    return trim(line);
}

std::string stripCppLineComment(const std::string &line) {
    bool inSingle = false;
    bool inDouble = false;
    bool escaped = false;
    for (std::size_t i = 0; i + 1 < line.size(); ++i) {
        const char c = line[i];
        if (escaped) {
            escaped = false;
            continue;
        }
        if (c == '\\') {
            escaped = true;
            continue;
        }
        if (!inDouble && c == '\'') {
            inSingle = !inSingle;
            continue;
        }
        if (!inSingle && c == '"') {
            inDouble = !inDouble;
            continue;
        }
        if (!inSingle && !inDouble && line[i] == '/' && line[i + 1] == '/') {
            return trim(line.substr(0, i));
        }
    }
    return trim(line);
}

std::vector<std::string> joinCppLogicalLines(const std::vector<std::string> &rawLines) {
    std::vector<std::string> out;
    std::string current;
    int parens = 0;
    int brackets = 0;
    int braces = 0;
    bool inSingle = false;
    bool inDouble = false;
    bool escaped = false;

    auto flush = [&]() {
        const std::string t = trim(current);
        if (!t.empty()) {
            out.push_back(t);
        }
        current.clear();
        parens = 0;
        brackets = 0;
        braces = 0;
        inSingle = false;
        inDouble = false;
        escaped = false;
    };

    auto hasTopLevelEquals = [&](const std::string &s) {
        bool ls = false;
        bool ld = false;
        bool esc = false;
        int p = 0;
        int b = 0;
        for (std::size_t i = 0; i < s.size(); ++i) {
            const char c = s[i];
            if (esc) {
                esc = false;
                continue;
            }
            if (c == '\\') {
                esc = true;
                continue;
            }
            if (!ld && c == '\'') {
                ls = !ls;
                continue;
            }
            if (!ls && c == '"') {
                ld = !ld;
                continue;
            }
            if (ls || ld) {
                continue;
            }
            if (c == '(') {
                ++p;
            } else if (c == ')') {
                if (p > 0) {
                    --p;
                }
            } else if (c == '[') {
                ++b;
            } else if (c == ']') {
                if (b > 0) {
                    --b;
                }
            } else if (p == 0 && b == 0 && c == '=') {
                if (i + 1 < s.size() && s[i + 1] == '=') {
                    continue;
                }
                if (i > 0 && (s[i - 1] == '<' || s[i - 1] == '>' || s[i - 1] == '!' || s[i - 1] == '=')) {
                    continue;
                }
                return true;
            }
        }
        return false;
    };

    for (const auto &rawLine : rawLines) {
        const std::string line = stripCppLineComment(rawLine);
        if (line.empty()) {
            continue;
        }

        if (line.rfind("#", 0) == 0 || line.rfind("template", 0) == 0) {
            flush();
            out.push_back(line);
            continue;
        }

        if (!current.empty()) {
            current.push_back(' ');
        }
        current += line;

        for (std::size_t i = 0; i < line.size(); ++i) {
            const char c = line[i];
            if (escaped) {
                escaped = false;
                continue;
            }
            if (c == '\\') {
                escaped = true;
                continue;
            }
            if (!inDouble && c == '\'') {
                inSingle = !inSingle;
                continue;
            }
            if (!inSingle && c == '"') {
                inDouble = !inDouble;
                continue;
            }
            if (inSingle || inDouble) {
                continue;
            }

            if (c == '(') {
                ++parens;
            } else if (c == ')') {
                if (parens > 0) {
                    --parens;
                }
            } else if (c == '[') {
                ++brackets;
            } else if (c == ']') {
                if (brackets > 0) {
                    --brackets;
                }
            } else if (c == '{') {
                ++braces;
            } else if (c == '}') {
                if (braces > 0) {
                    --braces;
                }
            }
        }

        const std::string t = trim(current);
        if (t.empty()) {
            current.clear();
            continue;
        }

        if (t == "}" || t == "};" || t == "{") {
            flush();
            continue;
        }

        if (!inSingle && !inDouble && parens == 0 && brackets == 0 && braces == 0 && t.back() == ';') {
            flush();
            continue;
        }

        if (!inSingle && !inDouble && parens == 0 && brackets == 0 && t.back() == '{') {
            if (!hasTopLevelEquals(t)) {
                flush();
                continue;
            }
        }
    }

    flush();
    return out;
}

std::vector<std::string> splitTopLevelArgs(const std::string &text) {
    std::vector<std::string> parts;
    std::string current;
    int parens = 0;
    int brackets = 0;
    int braces = 0;
    bool inSingle = false;
    bool inDouble = false;
    bool escaped = false;

    auto flush = [&]() {
        const std::string t = trim(current);
        if (!t.empty()) {
            parts.push_back(t);
        }
        current.clear();
    };

    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (escaped) {
            current.push_back(c);
            escaped = false;
            continue;
        }
        if (c == '\\') {
            current.push_back(c);
            escaped = true;
            continue;
        }
        if (!inDouble && c == '\'') {
            inSingle = !inSingle;
            current.push_back(c);
            continue;
        }
        if (!inSingle && c == '"') {
            inDouble = !inDouble;
            current.push_back(c);
            continue;
        }

        if (!inSingle && !inDouble) {
            if (c == '(')
                ++parens;
            else if (c == ')')
                --parens;
            else if (c == '[')
                ++brackets;
            else if (c == ']')
                --brackets;
            else if (c == '{')
                ++braces;
            else if (c == '}')
                --braces;

            if (c == ',' && parens == 0 && brackets == 0 && braces == 0) {
                flush();
                continue;
            }
        }

        current.push_back(c);
    }
    flush();
    return parts;
}

std::string stripTrailingSemicolon(std::string text) {
    text = trim(text);
    if (!text.empty() && text.back() == ';') {
        text.pop_back();
        text = trim(text);
    }
    return text;
}

static inline bool isIdentChar(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
}

std::string translatePythonBoolOpsToCpp(const std::string &expr) {
    std::string out;
    out.reserve(expr.size());
    bool inSingle = false;
    bool inDouble = false;
    bool escaped = false;

    for (std::size_t i = 0; i < expr.size(); ++i) {
        if (!inSingle && !inDouble) {
            if (expr.compare(i, 11, "std::string") == 0) {
                out += "std::wstring";
                i += 10;
                continue;
            }
        }
        if (!inSingle && !inDouble) {
            if (expr.compare(i, 11, "std::string") == 0) {
                out += "std::wstring";
                i += 10;
                continue;
            }
        }
        const char c = expr[i];

        if (escaped) {
            out.push_back(c);
            escaped = false;
            continue;
        }
        if (c == '\\') {
            out.push_back(c);
            escaped = true;
            continue;
        }

        if (!inDouble && c == '\'') {
            if (!inSingle && (i == 0 || expr[i - 1] != 'L')) {
                out.push_back('L');
            }
            inSingle = !inSingle;
            out.push_back(c);
            continue;
        }
        if (!inSingle && c == '"') {
            inDouble = !inDouble;
            out.push_back(c);
            continue;
        }

        if (!inSingle && !inDouble && (std::isalpha(static_cast<unsigned char>(c)) || c == '_')) {
            std::size_t j = i;
            while (j < expr.size() && isIdentChar(expr[j])) {
                ++j;
            }
            const std::string word = expr.substr(i, j - i);
            if (word == "and") {
                out += "&&";
            } else if (word == "or") {
                out += "||";
            } else if (word == "not") {
                out += "!";
            } else {
                out += word;
            }
            i = j - 1;
            continue;
        }

        out.push_back(c);
    }
    return out;
}

std::string translateCppBoolOpsToPython(const std::string &expr) {
    std::string out;
    out.reserve(expr.size());
    bool inSingle = false;
    bool inDouble = false;
    bool escaped = false;

    for (std::size_t i = 0; i < expr.size(); ++i) {
        const char c = expr[i];

        if (escaped) {
            out.push_back(c);
            escaped = false;
            continue;
        }
        if (c == '\\') {
            out.push_back(c);
            escaped = true;
            continue;
        }

        if (!inDouble && c == '\'') {
            const bool isOpening = !inSingle;
            if (isOpening) {
                if (i > 0 && expr[i - 1] == 'L' && (i == 1 || !isIdentChar(expr[i - 2]))) {
                    if (!out.empty() && out.back() == 'L') {
                        out.pop_back();
                    }
                }
                inSingle = true;
            } else {
                inSingle = false;
            }
            out.push_back('\'');
            continue;
        }
        if (!inSingle && c == '"') {
            const bool isOpening = !inDouble;
            if (isOpening) {
                if (i > 0 && expr[i - 1] == 'L' && (i == 1 || !isIdentChar(expr[i - 2]))) {
                    if (!out.empty() && out.back() == 'L') {
                        out.pop_back();
                    }
                }
                inDouble = true;
            } else {
                inDouble = false;
            }
            out.push_back('"');
            continue;
        }

        if (!inSingle && !inDouble) {
            if (c == '&' && i + 1 < expr.size() && expr[i + 1] == '&') {
                out += "and";
                ++i;
                continue;
            }
            if (c == '|' && i + 1 < expr.size() && expr[i + 1] == '|') {
                out += "or";
                ++i;
                continue;
            }
            if (c == '!' && !(i + 1 < expr.size() && expr[i + 1] == '=')) {
                out += "not ";
                continue;
            }

            if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
                std::size_t j = i;
                while (j < expr.size() && isIdentChar(expr[j])) {
                    ++j;
                }
                const std::string word = expr.substr(i, j - i);
                if (word == "true") {
                    out += "True";
                } else if (word == "false") {
                    out += "False";
                } else {
                    out += word;
                }
                i = j - 1;
                continue;
            }
        }

        out.push_back(c);
    }
    return out;
}

namespace {

struct CppStringPart {
    bool isString = false;
    std::string text;
};

std::vector<CppStringPart> splitCppStringLiterals(const std::string &text) {
    std::vector<CppStringPart> parts;
    std::string current;
    bool inSingle = false;
    bool inDouble = false;
    bool escaped = false;
    bool currentIsString = false;

    auto flush = [&]() {
        if (!current.empty()) {
            parts.push_back({currentIsString, current});
            current.clear();
        }
    };

    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (escaped) {
            current.push_back(c);
            escaped = false;
            continue;
        }
        if (c == '\\') {
            current.push_back(c);
            escaped = true;
            continue;
        }

        if (!inDouble && c == '\'') {
            if (!inSingle) {
                flush();
                currentIsString = true;
                inSingle = true;
                current.push_back(c);
            } else {
                current.push_back(c);
                inSingle = false;
                flush();
                currentIsString = false;
            }
            continue;
        }
        if (!inSingle && c == '"') {
            if (!inDouble) {
                flush();
                currentIsString = true;
                inDouble = true;
                current.push_back(c);
            } else {
                current.push_back(c);
                inDouble = false;
                flush();
                currentIsString = false;
            }
            continue;
        }

        current.push_back(c);
    }

    flush();
    return parts;
}

std::string rewriteCppExprOutsideStrings(std::string segment) {
    // std::to_string(x) -> str(x)
    segment = std::regex_replace(segment, std::regex(R"(std::to_string\s*\()"), "str(");

    // v.push_back(x) -> v.append(x)
    segment = std::regex_replace(segment, std::regex(R"((\b[A-Za-z_]\w*)\s*\.\s*push_back\s*\()"), "$1.append(");

    // v.empty() -> not v
    segment = std::regex_replace(segment, std::regex(R"(\bnot\s+([A-Za-z_]\w*)\s*\.\s*empty\s*\(\s*\))"), "$1");
    segment = std::regex_replace(segment, std::regex(R"((\b[A-Za-z_]\w*)\s*\.\s*empty\s*\(\s*\))"), "not $1");

    // s.find(x) != std::string::npos -> x in s
    segment = std::regex_replace(segment,
                                 std::regex(R"((\b[A-Za-z_]\w*)\s*\.\s*find\s*\(\s*([^)]+?)\s*\)\s*!=\s*std::(?:w)?string::npos)"),
                                 "$2 in $1");
    segment = std::regex_replace(segment,
                                 std::regex(R"((\b[A-Za-z_]\w*)\s*\.\s*find\s*\(\s*([^)]+?)\s*\)\s*==\s*std::(?:w)?string::npos)"),
                                 "$2 not in $1");

    return segment;
}

std::string translateCppExprToPython(const std::string &expr) {
    const std::string base = translateCppBoolOpsToPython(expr);
    const auto parts = splitCppStringLiterals(base);

    std::string out;
    out.reserve(base.size());
    for (const auto &p : parts) {
        if (p.isString) {
            out += p.text;
        } else {
            out += rewriteCppExprOutsideStrings(p.text);
        }
    }
    return trim(out);
}

std::string normalizeCppTypeForInput(std::string t) {
    t = trim(t);
    if (t.rfind("const ", 0) == 0) {
        t = trim(t.substr(6));
    }
    while (!t.empty() && (t.back() == '&' || t.back() == '*')) {
        t.pop_back();
    }
    return trim(t);
}

std::string pythonInputExprForCppType(const std::string &cppType) {
    const std::string t = normalizeCppTypeForInput(cppType);
    if (t == "int" || t == "long" || t == "short" || t == "std::size_t") {
        return "int(input())";
    }
    if (t == "double" || t == "float") {
        return "float(input())";
    }
    if (t == "char" || t == "wchar_t") {
        return "input().strip()";
    }
    return "input()";
}

std::string translateCppStatementToPython(const std::string &statement,
                                         const std::unordered_map<std::string, std::string> &varTypes) {
    std::string line = trim(stripTrailingSemicolon(statement));

    std::smatch match;
    if (std::regex_match(line, match, std::regex(R"(std::(?:w)?cin\s*>>\s*([A-Za-z_]\w*))"))) {
        const std::string name = std::string(match[1]);
        const auto it = varTypes.find(name);
        const std::string type = (it == varTypes.end()) ? std::string() : it->second;
        return name + " = " + pythonInputExprForCppType(type);
    }
    if (std::regex_match(line, match, std::regex(R"(std::getline\s*\(\s*std::(?:w)?cin\s*,\s*([A-Za-z_]\w*)\s*\))"))) {
        return std::string(match[1]) + " = input()";
    }

    if (std::regex_match(line, match, std::regex(R"(\+\+([A-Za-z_]\w*))"))) {
        return std::string(match[1]) + " += 1";
    }
    if (std::regex_match(line, match, std::regex(R"(([A-Za-z_]\w*)\+\+)"))) {
        return std::string(match[1]) + " += 1";
    }
    if (std::regex_match(line, match, std::regex(R"(--([A-Za-z_]\w*))"))) {
        return std::string(match[1]) + " -= 1";
    }
    if (std::regex_match(line, match, std::regex(R"(([A-Za-z_]\w*)--)"))) {
        return std::string(match[1]) + " -= 1";
    }

    return translateCppExprToPython(line);
}

bool stripTrailingNewlineEscapeFromStringLiteral(std::string &literal) {
    const std::string t = trim(literal);
    if (t.size() < 2) {
        return false;
    }
    const char q = t.front();
    if ((q != '"' && q != '\'') || t.back() != q) {
        return false;
    }
    if (t.size() >= 4 && t[t.size() - 3] == '\\' && t[t.size() - 2] == 'n') {
        literal = t.substr(0, t.size() - 3) + q;
        return true;
    }
    if (t.size() >= 6 && t[t.size() - 5] == '\\' && t[t.size() - 4] == 'r' && t[t.size() - 3] == '\\' &&
        t[t.size() - 2] == 'n') {
        literal = t.substr(0, t.size() - 5) + q;
        return true;
    }
    return false;
}

} // namespace

struct FStringPart {
    bool isExpr = false;
    std::string text;
};

bool isPythonFStringLiteral(const std::string &expr) {
    const std::string t = trim(expr);
    if (t.size() < 3) {
        return false;
    }
    const char prefix = t.front();
    const char quote = t[1];
    if ((prefix != 'f' && prefix != 'F') || (quote != '"' && quote != '\'')) {
        return false;
    }
    return t.back() == quote;
}

bool parsePythonFString(const std::string &expr, std::vector<FStringPart> &parts) {
    parts.clear();
    const std::string t = trim(expr);
    if (!isPythonFStringLiteral(t)) {
        return false;
    }
    const char quote = t[1];
    const std::string content = t.substr(2, t.size() - 3);

    std::string literal;
    std::string exprPart;
    bool inExpr = false;
    int braceDepth = 0;

    for (std::size_t i = 0; i < content.size(); ++i) {
        const char c = content[i];
        if (!inExpr) {
            if (c == '{' && i + 1 < content.size() && content[i + 1] == '{') {
                literal.push_back('{');
                ++i;
                continue;
            }
            if (c == '}' && i + 1 < content.size() && content[i + 1] == '}') {
                literal.push_back('}');
                ++i;
                continue;
            }
            if (c == '{') {
                if (!literal.empty()) {
                    parts.push_back({false, literal});
                    literal.clear();
                }
                inExpr = true;
                braceDepth = 1;
                exprPart.clear();
                continue;
            }
            literal.push_back(c);
            continue;
        }

        if (c == '{') {
            ++braceDepth;
            exprPart.push_back(c);
            continue;
        }
        if (c == '}') {
            --braceDepth;
            if (braceDepth == 0) {
                parts.push_back({true, trim(exprPart)});
                inExpr = false;
                continue;
            }
        }
        exprPart.push_back(c);
    }

    if (inExpr) {
        return false;
    }
    if (!literal.empty()) {
        parts.push_back({false, literal});
    }
    (void)quote;
    return true;
}

std::string makeRawStringLiteral(const std::string &text) {
    std::string delim = "PY";
    while (text.find(")" + delim + "\"") != std::string::npos) {
        delim.push_back('X');
    }
    return "std::string(R\"" + delim + "(" + text + ")" + delim + "\")";
}

bool parsePythonListAppend(const std::string &expr, std::string &listName, std::string &argExpr) {
    std::smatch match;
    const std::string trimmed = trim(expr);
    if (std::regex_match(trimmed, match, std::regex(R"((\w+)\.append\s*\((.*)\)\s*)"))) {
        listName = std::string(match[1]);
        argExpr = trim(std::string(match[2]));
        return true;
    }
    return false;
}

bool parsePythonListClear(const std::string &expr, std::string &listName) {
    std::smatch match;
    const std::string trimmed = trim(expr);
    if (std::regex_match(trimmed, match, std::regex(R"((\w+)\.clear\s*\(\s*\)\s*)"))) {
        listName = std::string(match[1]);
        return true;
    }
    return false;
}

bool containsPythonCall(const std::string &expr, const std::string &callName) {
    bool inSingle = false;
    bool inDouble = false;
    bool escaped = false;
    for (std::size_t i = 0; i < expr.size(); ++i) {
        const char c = expr[i];
        if (escaped) {
            escaped = false;
            continue;
        }
        if (c == '\\') {
            escaped = true;
            continue;
        }
        if (!inDouble && c == '\'') {
            inSingle = !inSingle;
            continue;
        }
        if (!inSingle && c == '"') {
            inDouble = !inDouble;
            continue;
        }
        if (inSingle || inDouble) {
            continue;
        }
        if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
            std::size_t j = i;
            while (j < expr.size() && isIdentChar(expr[j])) {
                ++j;
            }
            const std::string word = expr.substr(i, j - i);
            if (word == callName) {
                std::size_t k = j;
                while (k < expr.size() && std::isspace(static_cast<unsigned char>(expr[k]))) {
                    ++k;
                }
                if (k < expr.size() && expr[k] == '(') {
                    return true;
                }
            }
            i = j - 1;
        }
    }
    return false;
}

bool containsPythonBoolLiteral(const std::string &expr) {
    bool inSingle = false;
    bool inDouble = false;
    bool escaped = false;
    for (std::size_t i = 0; i < expr.size(); ++i) {
        const char c = expr[i];
        if (escaped) {
            escaped = false;
            continue;
        }
        if (c == '\\') {
            escaped = true;
            continue;
        }
        if (!inDouble && c == '\'') {
            inSingle = !inSingle;
            continue;
        }
        if (!inSingle && c == '"') {
            inDouble = !inDouble;
            continue;
        }
        if (inSingle || inDouble) {
            continue;
        }
        if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
            std::size_t j = i;
            while (j < expr.size() && isIdentChar(expr[j])) {
                ++j;
            }
            const std::string word = expr.substr(i, j - i);
            if (word == "True" || word == "False") {
                return true;
            }
            i = j - 1;
        }
    }
    return false;
}

bool containsPythonMethodCall(const std::string &expr, const std::string &methodName) {
    bool inSingle = false;
    bool inDouble = false;
    bool escaped = false;
    for (std::size_t i = 0; i < expr.size(); ++i) {
        const char c = expr[i];
        if (escaped) {
            escaped = false;
            continue;
        }
        if (c == '\\') {
            escaped = true;
            continue;
        }
        if (!inDouble && c == '\'') {
            inSingle = !inSingle;
            continue;
        }
        if (!inSingle && c == '"') {
            inDouble = !inDouble;
            continue;
        }
        if (inSingle || inDouble) {
            continue;
        }
        if (c == '.' && i + 1 < expr.size()) {
            const std::size_t start = i + 1;
            if (expr.compare(start, methodName.size(), methodName) == 0) {
                std::size_t k = start + methodName.size();
                while (k < expr.size() && std::isspace(static_cast<unsigned char>(expr[k]))) {
                    ++k;
                }
                if (k < expr.size() && expr[k] == '(') {
                    return true;
                }
            }
        }
    }
    return false;
}

bool parsePythonSplitCall(const std::string &expr, std::string &baseExpr, std::string &delimExpr) {
    std::smatch match;
    const std::string trimmed = trim(expr);
    if (std::regex_match(trimmed, match, std::regex(R"((.+)\.split\s*\((.*)\)\s*)"))) {
        baseExpr = trim(std::string(match[1]));
        delimExpr = trim(std::string(match[2]));
        return true;
    }
    return false;
}

bool splitTopLevelIn(const std::string &expr, std::string &lhs, std::string &rhs, bool &negated) {
    bool inSingle = false;
    bool inDouble = false;
    bool escaped = false;
    int depth = 0;

    const auto isBoundary = [&](std::size_t pos) {
        if (pos == 0) {
            return true;
        }
        return !isIdentChar(expr[pos - 1]);
    };
    const auto isBoundaryAfter = [&](std::size_t pos) {
        if (pos >= expr.size()) {
            return true;
        }
        return !isIdentChar(expr[pos]);
    };

    for (std::size_t i = 0; i < expr.size(); ++i) {
        const char c = expr[i];
        if (escaped) {
            escaped = false;
            continue;
        }
        if (c == '\\') {
            escaped = true;
            continue;
        }
        if (!inDouble && c == '\'') {
            inSingle = !inSingle;
            continue;
        }
        if (!inSingle && c == '"') {
            inDouble = !inDouble;
            continue;
        }
        if (inSingle || inDouble) {
            continue;
        }
        if (c == '(' || c == '[' || c == '{') {
            ++depth;
            continue;
        }
        if (c == ')' || c == ']' || c == '}') {
            if (depth > 0) {
                --depth;
            }
            continue;
        }
        if (depth != 0) {
            continue;
        }

        if (i + 3 <= expr.size() && expr.compare(i, 3, "not") == 0 && isBoundary(i) && isBoundaryAfter(i + 3)) {
            std::size_t j = i + 3;
            while (j < expr.size() && std::isspace(static_cast<unsigned char>(expr[j]))) {
                ++j;
            }
            if (j + 2 <= expr.size() && expr.compare(j, 2, "in") == 0 && isBoundaryAfter(j + 2)) {
                lhs = trim(expr.substr(0, i));
                rhs = trim(expr.substr(j + 2));
                negated = true;
                return true;
            }
        }
        if (i + 2 <= expr.size() && expr.compare(i, 2, "in") == 0 && isBoundary(i) && isBoundaryAfter(i + 2)) {
            lhs = trim(expr.substr(0, i));
            rhs = trim(expr.substr(i + 2));
            negated = false;
            return true;
        }
    }
    return false;
}

std::string replacePythonBuiltins(const std::string &expr) {
    std::string out;
    out.reserve(expr.size());
    bool inSingle = false;
    bool inDouble = false;
    bool escaped = false;

    for (std::size_t i = 0; i < expr.size(); ++i) {
        const char c = expr[i];
        if (escaped) {
            out.push_back(c);
            escaped = false;
            continue;
        }
        if (c == '\\') {
            out.push_back(c);
            escaped = true;
            continue;
        }
        if (!inDouble && c == '\'') {
            inSingle = !inSingle;
            out.push_back(c);
            continue;
        }
        if (!inSingle && c == '"') {
            inDouble = !inDouble;
            out.push_back(c);
            continue;
        }
        if (inSingle || inDouble) {
            out.push_back(c);
            continue;
        }

        if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
            std::size_t j = i;
            while (j < expr.size() && isIdentChar(expr[j])) {
                ++j;
            }
            const std::string word = expr.substr(i, j - i);
            std::size_t k = j;
            while (k < expr.size() && std::isspace(static_cast<unsigned char>(expr[k]))) {
                ++k;
            }
            const bool isCall = (k < expr.size() && expr[k] == '(');
            if (isCall) {
                if (word == "input") {
                    out += "py_input";
                } else if (word == "float") {
                    out += "py_float";
                } else if (word == "int") {
                    out += "py_int";
                } else if (word == "str") {
                    out += "py_to_string";
                } else if (word == "len") {
                    out += "py_len";
                } else {
                    out += word;
                }
            } else {
                out += word;
            }
            i = j - 1;
            continue;
        }
        out.push_back(c);
    }
    return out;
}

std::string translatePythonExprToCpp(const std::string &expr);

std::string translatePythonFStringToCpp(const std::string &expr) {
    std::vector<FStringPart> parts;
    if (!parsePythonFString(expr, parts)) {
        return {};
    }
    std::string out;
    bool first = true;
    for (const auto &p : parts) {
        std::string piece;
        if (p.isExpr) {
            const std::string inner = translatePythonExprToCpp(p.text);
            piece = "py_to_string(" + inner + ")";
        } else {
            piece = makeRawStringLiteral(p.text);
        }
        if (!first) {
            out += " + ";
        }
        out += piece;
        first = false;
    }
    if (out.empty()) {
        return "std::string()";
    }
    return out;
}

std::string translatePythonExprToCpp(const std::string &expr) {
    const std::string t = trim(expr);
    if (t.empty()) {
        return t;
    }
    if (isPythonFStringLiteral(t)) {
        const std::string fexpr = translatePythonFStringToCpp(t);
        if (!fexpr.empty()) {
            return fexpr;
        }
    }
    std::string splitBase;
    std::string splitDelim;
    if (parsePythonSplitCall(t, splitBase, splitDelim)) {
        if (splitDelim.empty()) {
            return "py_split(" + translatePythonExprToCpp(splitBase) + ")";
        }
        return "py_split(" + translatePythonExprToCpp(splitBase) + ", " + translatePythonExprToCpp(splitDelim) + ")";
    }
    const std::string replaced = replacePythonBuiltins(t);
    return translatePythonBoolOpsToCpp(replaced);
}

std::string translatePythonConditionToCpp(const std::string &expr, const std::unordered_set<std::string> &listVars,
                                          const std::unordered_set<std::string> &charVars, bool useValueList) {
    const std::string t = trim(expr);
    std::smatch match;
    std::string inLeft;
    std::string inRight;
    bool negated = false;
    if (splitTopLevelIn(t, inLeft, inRight, negated)) {
        const std::string left = translatePythonExprToCpp(inLeft);
        const std::string right = translatePythonExprToCpp(inRight);
        const std::string rightName = trim(inRight);
        std::string cond;
        if (listVars.count(rightName) > 0) {
            const std::string listExpr = useValueList ? ("py_list(" + rightName + ")") : rightName;
            cond = "std::find(" + listExpr + ".begin(), " + listExpr + ".end(), " + left + ") != " + listExpr + ".end()";
        } else {
            cond = right + ".find(" + left + ") != std::string::npos";
        }
        if (negated) {
            return "!(" + cond + ")";
        }
        return cond;
    }
    if (std::regex_match(t, match, std::regex(R"(not\s+([A-Za-z_]\w*))"))) {
        const std::string name = std::string(match[1]);
        if (listVars.count(name) > 0) {
            return useValueList ? ("py_list(" + name + ").empty()") : (name + ".empty()");
        }
    }
    if (std::regex_match(t, match, std::regex(R"(([A-Za-z_]\w*))"))) {
        const std::string name = std::string(match[1]);
        if (listVars.count(name) > 0) {
            return useValueList ? ("!py_list(" + name + ").empty()") : ("!" + name + ".empty()");
        }
    }
    if (std::regex_match(t, match, std::regex(R"(^([A-Za-z_]\w*)\s*([=!]=)\s*\"(.)\"\s*$)"))) {
        const std::string name = std::string(match[1]);
        if (charVars.count(name) > 0) {
            return name + " " + std::string(match[2]) + " '" + std::string(match[3]) + "'";
        }
    }
    return translatePythonExprToCpp(expr);
}

void visitExpressions(const std::vector<Node> &nodes, const std::function<void(const std::string &)> &fn) {
    for (const auto &n : nodes) {
        switch (n.type) {
        case Node::Type::If:
        case Node::Type::While:
            fn(n.expression);
            break;
        case Node::Type::For:
            if (n.forStyle == Node::ForStyle::Classic) {
                fn(n.init);
                fn(n.condition);
                fn(n.increment);
            } else {
                fn(n.expression);
                for (const auto &arg : n.rangeArgs) {
                    fn(arg);
                }
            }
            break;
        case Node::Type::Print:
        case Node::Type::Expr:
        case Node::Type::Return:
            fn(n.expression);
            break;
        case Node::Type::VarDecl:
            fn(n.initializer);
            break;
        default:
            break;
        }
        visitExpressions(n.body, fn);
        for (const auto &e : n.elifs) {
            visitExpressions(e.body, fn);
        }
        visitExpressions(n.elseBody, fn);
    }
}

bool hasPythonFStringUsage(const std::vector<Node> &nodes) {
    bool found = false;
    visitExpressions(nodes, [&](const std::string &expr) {
        if (!found && isPythonFStringLiteral(expr)) {
            found = true;
        }
    });
    return found;
}

bool hasPythonCallUsage(const std::vector<Node> &nodes, const std::string &callName) {
    bool found = false;
    visitExpressions(nodes, [&](const std::string &expr) {
        if (!found && containsPythonCall(expr, callName)) {
            found = true;
        }
    });
    return found;
}

bool hasPythonBoolLiteralUsage(const std::vector<Node> &nodes) {
    bool found = false;
    visitExpressions(nodes, [&](const std::string &expr) {
        if (!found && containsPythonBoolLiteral(expr)) {
            found = true;
        }
    });
    return found;
}

bool containsNonAsciiInStringLiteral(const std::string &expr) {
    bool inSingle = false;
    bool inDouble = false;
    bool escaped = false;
    for (std::size_t i = 0; i < expr.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(expr[i]);
        if (escaped) {
            escaped = false;
            continue;
        }
        if (c == '\\') {
            escaped = true;
            continue;
        }
        if (!inDouble && c == '\'') {
            inSingle = !inSingle;
            continue;
        }
        if (!inSingle && c == '"') {
            inDouble = !inDouble;
            continue;
        }
        if ((inSingle || inDouble) && c >= 128) {
            return true;
        }
    }
    return false;
}

bool hasPythonSplitUsage(const std::vector<Node> &nodes) {
    bool found = false;
    visitExpressions(nodes, [&](const std::string &expr) {
        if (!found && containsPythonMethodCall(expr, "split")) {
            found = true;
        }
    });
    return found;
}

bool hasPythonLenUsage(const std::vector<Node> &nodes) {
    return hasPythonCallUsage(nodes, "len");
}

bool hasNonAsciiStringLiteralUsage(const std::vector<Node> &nodes) {
    bool found = false;
    visitExpressions(nodes, [&](const std::string &expr) {
        if (!found && containsNonAsciiInStringLiteral(expr)) {
            found = true;
        }
    });
    return found;
}

std::string replaceAll(std::string text, const std::string &from, const std::string &to) {
    if (from.empty()) {
        return text;
    }
    std::size_t pos = 0;
    while ((pos = text.find(from, pos)) != std::string::npos) {
        text.replace(pos, from.size(), to);
        pos += to.size();
    }
    return text;
}

std::string widenCppStringLiterals(const std::string &expr) {
    std::string out;
    out.reserve(expr.size() + 8);
    bool inSingle = false;
    bool inDouble = false;
    bool escaped = false;

    for (std::size_t i = 0; i < expr.size(); ++i) {
        std::size_t rawStart = std::string::npos;
        if (expr[i] == 'R' && i + 1 < expr.size() && expr[i + 1] == '"') {
            rawStart = i;
        } else if (expr[i] == 'L' && i + 2 < expr.size() && expr[i + 1] == 'R' && expr[i + 2] == '"') {
            rawStart = i + 1;
        }
        if (rawStart != std::string::npos) {
            const std::size_t delimStart = rawStart + 2;
            const std::size_t delimEnd = expr.find('(', delimStart);
            if (delimEnd != std::string::npos) {
                const std::string delim = expr.substr(delimStart, delimEnd - delimStart);
                const std::string closeSeq = ")" + delim + "\"";
                const std::size_t closePos = expr.find(closeSeq, delimEnd + 1);
                if (closePos != std::string::npos) {
                    out += "LR\"";
                    out += delim;
                    out += "(";
                    out.append(expr, delimEnd + 1, closePos - (delimEnd + 1));
                    out += closeSeq;
                    i = closePos + closeSeq.size() - 1;
                    continue;
                }
            }
        }
        const char c = expr[i];
        if (escaped) {
            out.push_back(c);
            escaped = false;
            continue;
        }
        if (c == '\\') {
            out.push_back(c);
            escaped = true;
            continue;
        }
        if (!inDouble && c == '\'') {
            inSingle = !inSingle;
            out.push_back(c);
            continue;
        }
        if (!inSingle && c == '"') {
            if (!inDouble) {
                if (i > 0 && (expr[i - 1] == 'L' || expr[i - 1] == 'R')) {
                    out.push_back('"');
                } else {
                    out.push_back('L');
                    out.push_back('"');
                }
                inDouble = true;
            } else {
                out.push_back('"');
                inDouble = false;
            }
            continue;
        }
        out.push_back(c);
    }
    return out;
}

std::string widenCppCharLiterals(const std::string &expr) {
    std::string out;
    out.reserve(expr.size() + 4);
    bool inSingle = false;
    bool inDouble = false;
    bool escaped = false;

    for (std::size_t i = 0; i < expr.size(); ++i) {
        const char c = expr[i];
        if (escaped) {
            out.push_back(c);
            escaped = false;
            continue;
        }
        if (c == '\\') {
            out.push_back(c);
            escaped = true;
            continue;
        }
        if (!inDouble && c == '\'') {
            if (!inSingle) {
                if (i > 0 && expr[i - 1] == 'L') {
                    out.push_back('\'');
                } else {
                    out.push_back('L');
                    out.push_back('\'');
                }
                inSingle = true;
            } else {
                out.push_back('\'');
                inSingle = false;
            }
            continue;
        }
        if (!inSingle && c == '"') {
            inDouble = !inDouble;
        }
        out.push_back(c);
    }
    return out;
}

std::unordered_set<std::string> collectListVars(const std::vector<Node> &nodes) {
    std::unordered_set<std::string> result;
    std::function<void(const std::vector<Node> &)> walk = [&](const std::vector<Node> &block) {
        for (const auto &n : block) {
            if (n.type == Node::Type::VarDecl && n.isArray && !n.varName.empty()) {
                result.insert(n.varName);
            }
            walk(n.body);
            for (const auto &e : n.elifs) {
                walk(e.body);
            }
            walk(n.elseBody);
        }
    };
    walk(nodes);
    return result;
}

std::unordered_set<std::string> collectCharIterVars(const std::vector<Node> &nodes, const std::unordered_set<std::string> &listVars) {
    std::unordered_set<std::string> result;
    std::function<void(const std::vector<Node> &)> walk = [&](const std::vector<Node> &block) {
        for (const auto &n : block) {
            if (n.type == Node::Type::For && n.forStyle == Node::ForStyle::Iterable) {
                const std::string expr = trim(n.expression);
                if (!expr.empty() && std::regex_match(expr, std::regex(R"([A-Za-z_]\w*)"))) {
                    if (listVars.count(expr) == 0) {
                        result.insert(n.name);
                    }
                } else if (!expr.empty() && (expr.front() == '"' || expr.front() == '\'')) {
                    result.insert(n.name);
                }
            }
            walk(n.body);
            for (const auto &e : n.elifs) {
                walk(e.body);
            }
            walk(n.elseBody);
        }
    };
    walk(nodes);
    return result;
}

bool hasListAppendOrClear(const std::vector<Node> &nodes) {
    bool found = false;
    visitExpressions(nodes, [&](const std::string &expr) {
        if (found) {
            return;
        }
        std::string name;
        std::string arg;
        if (parsePythonListAppend(expr, name, arg) || parsePythonListClear(expr, name)) {
            found = true;
        }
    });
    return found;
}

bool hasListTruthinessUsage(const std::vector<Node> &nodes, const std::unordered_set<std::string> &listVars) {
    bool found = false;
    std::function<void(const std::vector<Node> &)> walk = [&](const std::vector<Node> &block) {
        for (const auto &n : block) {
            if (n.type == Node::Type::If || n.type == Node::Type::While) {
                const std::string t = trim(n.expression);
                std::smatch match;
                if (std::regex_match(t, match, std::regex(R"(not\s+([A-Za-z_]\w*))"))) {
                    if (listVars.count(std::string(match[1])) > 0) {
                        found = true;
                        return;
                    }
                } else if (std::regex_match(t, match, std::regex(R"(([A-Za-z_]\w*))"))) {
                    if (listVars.count(std::string(match[1])) > 0) {
                        found = true;
                        return;
                    }
                }
            }
            walk(n.body);
            for (const auto &e : n.elifs) {
                walk(e.body);
            }
            walk(n.elseBody);
            if (found) {
                return;
            }
        }
    };
    walk(nodes);
    return found;
}

static inline std::string mapPythonTypeHintToCpp(const std::string &hint) {
    const std::string h = trim(hint);
    if (h == "int") {
        return "int";
    }
    if (h == "float") {
        return "double";
    }
    if (h == "bool") {
        return "bool";
    }
    if (h == "str" || h == "string") {
        return "std::string";
    }
    return {};
}

// По возможности определяем, гарантирует ли блок возврат значения `return <expr>` по всем путям выполнения.
bool allPathsReturnValue(const std::vector<Node> &block) {
    for (const auto &n : block) {
        if (n.type == Node::Type::Function) {
            continue;
        }
        if (n.type == Node::Type::Return && !trim(n.expression).empty()) {
            return true;
        }
        if (n.type == Node::Type::If) {
            const bool thenR = allPathsReturnValue(n.body);
            bool elifR = !n.elifs.empty();
            for (const auto &en : n.elifs) {
                elifR = elifR && allPathsReturnValue(en.body);
            }
            const bool elseR = !n.elseBody.empty() && allPathsReturnValue(n.elseBody);
            if (thenR && elifR && elseR) {
                return true;
            }
        }
    }
    return false;
}

std::string unwrapValueConstructor(std::string text) {
    text = trim(text);
    std::smatch m;
    if (std::regex_match(text, m, std::regex(R"(^Value\s*\(\s*(.*)\s*\)$)"))) {
        return trim(std::string(m[1]));
    }
    return text;
}

std::string unwrapPyToString(std::string text) {
    text = trim(text);
    std::smatch m;
    if (std::regex_match(text, m, std::regex(R"(^py_to_string\s*\(\s*(.*)\s*\)$)"))) {
        return trim(std::string(m[1]));
    }
    return text;
}

std::string sanitizePythonIdentifier(std::string text) {
    text = trim(text);
    if (text.rfind("**", 0) == 0) {
        text.erase(0, 2);
    } else if (text.rfind("*", 0) == 0) {
        text.erase(0, 1);
    }

    const auto eq = text.find('=');
    if (eq != std::string::npos) {
        text = trim(text.substr(0, eq));
    }
    const auto colon = text.find(':');
    if (colon != std::string::npos) {
        text = trim(text.substr(0, colon));
    }

    std::smatch m;
    if (std::regex_match(text, m, std::regex(R"(([A-Za-z_]\w*))"))) {
        return std::string(m[1]);
    }
    return {};
}

std::string extractCppParamName(std::string text) {
    text = trim(text);
    if (text.empty()) {
        return {};
    }
    const auto eq = text.find('=');
    if (eq != std::string::npos) {
        text = trim(text.substr(0, eq));
    }

    // Если вообще нет разделителей, скорее всего это параметр без имени (только тип, например `int`).
    // В этом случае возвращаем пусто, а вызывающий код подставит argN.
    if (text.find_first_of(" \t*&") == std::string::npos) {
        return {};
    }

    std::smatch match;
    // Ищем последний идентификатор (игнорируем токены `*` и `&`).
    if (std::regex_search(text, match, std::regex(R"((?:.*\b)?([A-Za-z_]\w*)\b\s*$)"))) {
        return std::string(match[1]);
    }
    return {};
}

void appendPythonInlineStatement(std::vector<Node> &block, const std::string &statement) {
    const std::string line = trim(statement);
    if (line.empty()) {
        return;
    }
    std::smatch match;

    if (line == "break") {
        block.push_back(Node{Node::Type::Break});
        return;
    }
    if (line == "continue") {
        block.push_back(Node{Node::Type::Continue});
        return;
    }
    if (line == "pass") {
        block.push_back(Node{Node::Type::Pass});
        return;
    }
    if (std::regex_match(line, match, std::regex(R"(print\((.*)\))"))) {
        Node node{Node::Type::Print};
        node.expression = match[1];
        block.push_back(node);
        return;
    }
    if (std::regex_match(line, match, std::regex(R"(return(?:\s+(.*))?$)"))) {
        Node node{Node::Type::Return};
        node.expression = match.size() > 1 ? std::string(match[1]) : "";
        block.push_back(node);
        return;
    }
    if (std::regex_match(line, match, std::regex(R"((\w+)\s*=(?!=)\s*(.+)$)"))) {
        Node node{Node::Type::VarDecl};
        node.varName = match[1];
        node.initializer = trim(match[2]);
        if (!node.initializer.empty() && node.initializer.front() == '[' && node.initializer.back() == ']') {
            node.isArray = true;
            const std::string inside = node.initializer.substr(1, node.initializer.size() - 2);
            if (std::regex_search(inside, std::regex(R"(\bfor\b.+\bin\b)"))) {
                throw std::runtime_error("List comprehensions are not supported");
            }
        }
        node.isDeclaration = false;
        block.push_back(node);
        return;
    }

    Node expr{Node::Type::Expr};
    expr.expression = line;
    block.push_back(expr);
}

Node *findNearestIf(std::vector<Node> &block) {
    for (std::size_t i = block.size(); i-- > 0;) {
        if (block[i].type == Node::Type::If) {
            return &block[i];
        }
    }
    return nullptr;
}

} // анонимное пространство имён



void validatePythonBlocks(const std::vector<Node> &nodes) {
    for (const auto &node : nodes) {
        switch (node.type) {
        case Node::Type::Function:
            if (node.body.empty()) {
                throw std::runtime_error("Python block structure error: function body is missing");
            }
            validatePythonBlocks(node.body);
            break;
        case Node::Type::If:
            if (node.body.empty()) {
                throw std::runtime_error("Python block structure error: 'if' body is missing");
            }
            validatePythonBlocks(node.body);
            for (const auto &elifNode : node.elifs) {
                if (elifNode.body.empty()) {
                    throw std::runtime_error("Python block structure error: 'elif' body is missing");
                }
                validatePythonBlocks(elifNode.body);
            }
            if (node.hasElse) {
                if (node.elseBody.empty()) {
                    throw std::runtime_error("Python block structure error: 'else' body is missing");
                }
                validatePythonBlocks(node.elseBody);
            }
            break;
        case Node::Type::For:
            if (node.body.empty()) {
                throw std::runtime_error("Python block structure error: 'for' body is missing");
            }
            validatePythonBlocks(node.body);
            break;
        case Node::Type::While:
            if (node.body.empty()) {
                throw std::runtime_error("Python block structure error: 'while' body is missing");
            }
            validatePythonBlocks(node.body);
            break;
        default:
            break;
        }
    }
}

std::vector<Node> parsePython(const std::string &code) {
    std::vector<Node> roots;
    std::vector<std::vector<Node> *> stack;
    stack.push_back(&roots);

    const auto lines = splitLines(code);
    std::string pendingCppSpecifiers;

    for (const auto &rawLine : lines) {
        std::size_t spaces = 0;
        std::size_t pos = 0;
        bool hasLeadingTab = false;
        while (pos < rawLine.size() && (rawLine[pos] == ' ' || rawLine[pos] == '\t')) {
            if (rawLine[pos] == '\t') {
                hasLeadingTab = true;
            } else {
                ++spaces;
            }
            ++pos;
        }

        const std::string stripped = trim(rawLine.substr(pos));
        if (stripped.empty()) {
            continue;
        }
        if (stripped.rfind("#", 0) == 0) {
            std::smatch dm;
            if (std::regex_match(stripped, dm, std::regex(R"(#\s*cpp\s*:\s*(.+)\s*)"))) {
                pendingCppSpecifiers = trim(std::string(dm[1]));
            }
            continue;
        }

        if (hasLeadingTab) {
            throw std::runtime_error("Tabs are not supported for indentation; use 4 spaces");
        }
        if (spaces % 4 != 0) {
            throw std::runtime_error("Indentation must be a multiple of 4 spaces");
        }
        const auto currentIndent = spaces / 4;

        std::string line = trim(stripPythonComment(rawLine));
        if (line.empty()) {
            continue;
        }

        while (stack.size() > currentIndent + 1) {
            stack.pop_back();
        }
        if (stack.size() != currentIndent + 1) {
            throw std::runtime_error("Unexpected indentation level");
        }

        auto &currentBlock = *stack.back();

        std::smatch match;
        if (std::regex_match(
                line, match,
                std::regex(R"(def\s+(\w+)\s*\(([^)]*)\)\s*(?:->\s*([^\s:]+)\s*)?:\s*(.*)$)"))) {
            if (currentIndent > 0) {
                throw std::runtime_error("Nested functions are not supported");
            }
            Node fn{Node::Type::Function};
            fn.name = match[1];

            if (!pendingCppSpecifiers.empty()) {
                fn.cppSpecifiers = pendingCppSpecifiers;
                pendingCppSpecifiers.clear();
            }

            const std::string retHint = trim(match[3]);
            if (!retHint.empty()) {
                const std::string mapped = mapPythonTypeHintToCpp(retHint);
                if (!mapped.empty()) {
                    fn.returnType = mapped;
                }
            }

            const std::string params = trim(match[2]);
            if (!params.empty()) {
                std::stringstream ps(params);
                std::string param;
                while (std::getline(ps, param, ',')) {
                    std::string tok = trim(param);
                    if (tok.empty()) {
                        continue;
                    }
                    const auto eqPos = tok.find('=');
                    if (eqPos != std::string::npos) {
                        tok = trim(tok.substr(0, eqPos));
                    }

                    std::string name = tok;
                    std::string hint;
                    const auto colonPos = tok.find(':');
                    if (colonPos != std::string::npos) {
                        name = trim(tok.substr(0, colonPos));
                        hint = trim(tok.substr(colonPos + 1));
                    }

                    fn.params.push_back(name);
                    fn.paramTypeHints.push_back(mapPythonTypeHintToCpp(hint));
                }
            }
            currentBlock.push_back(fn);
            const std::string tail = trim(match[4]);
            if (!tail.empty()) {
                appendPythonInlineStatement(currentBlock.back().body, tail);
            } else {
                stack.push_back(&currentBlock.back().body);
            }
            continue;
        }

        if (std::regex_match(line, match, std::regex(R"(elif\s+(.+?)\s*:\s*(.*)$)"))) {
            if (currentBlock.empty() || currentBlock.back().type != Node::Type::If) {
                throw std::runtime_error("'elif' without a preceding 'if'");
            }
            Node elifNode{Node::Type::If};
            elifNode.expression = match[1];
            currentBlock.back().elifs.push_back(elifNode);
            const std::string tail = trim(match[2]);
            if (!tail.empty()) {
                appendPythonInlineStatement(currentBlock.back().elifs.back().body, tail);
            } else {
                stack.push_back(&currentBlock.back().elifs.back().body);
            }
            continue;
        }

        if (std::regex_match(line, match, std::regex(R"(else\s*:\s*(.*)$)"))) {
            if (currentBlock.empty() || currentBlock.back().type != Node::Type::If) {
                throw std::runtime_error("'else' without a preceding 'if'");
            }
            currentBlock.back().hasElse = true;
            const std::string tail = trim(match[1]);
            if (!tail.empty()) {
                appendPythonInlineStatement(currentBlock.back().elseBody, tail);
            } else {
                stack.push_back(&currentBlock.back().elseBody);
            }
            continue;
        }

        if (std::regex_match(line, match, std::regex(R"(if\s+(.+?)\s*:\s*(.*)$)"))) {
            Node node{Node::Type::If};
            node.expression = match[1];
            currentBlock.push_back(node);
            const std::string tail = trim(match[2]);
            if (!tail.empty()) {
                appendPythonInlineStatement(currentBlock.back().body, tail);
            } else {
                stack.push_back(&currentBlock.back().body);
            }
            continue;
        }

        if (std::regex_match(line, match, std::regex(R"(for\s+(\w+)\s+in\s+(.+?)\s*:\s*(.*)$)"))) {
            Node node{Node::Type::For};
            node.name = match[1];
            node.expression = trim(match[2]);

            std::smatch rangeMatch;
            if (std::regex_match(node.expression, rangeMatch, std::regex(R"(range\((.*)\))"))) {
                node.forStyle = Node::ForStyle::Range;
                std::stringstream rs(rangeMatch[1]);
                std::string part;
                while (std::getline(rs, part, ',')) {
                    node.rangeArgs.push_back(trim(part));
                }
            } else {
                node.forStyle = Node::ForStyle::Iterable;
            }

            currentBlock.push_back(node);
            const std::string tail = trim(match[3]);
            if (!tail.empty()) {
                appendPythonInlineStatement(currentBlock.back().body, tail);
            } else {
                stack.push_back(&currentBlock.back().body);
            }
            continue;
        }

        if (std::regex_match(line, match, std::regex(R"(while\s+(.+?)\s*:\s*(.*)$)"))) {
            Node node{Node::Type::While};
            node.expression = match[1];
            currentBlock.push_back(node);
            const std::string tail = trim(match[2]);
            if (!tail.empty()) {
                appendPythonInlineStatement(currentBlock.back().body, tail);
            } else {
                stack.push_back(&currentBlock.back().body);
            }
            continue;
        }

        if (std::regex_match(line, match, std::regex(R"(print\((.*)\))"))) {
            Node node{Node::Type::Print};
            node.expression = match[1];
            currentBlock.push_back(node);
            continue;
        }

        if (std::regex_match(line, match, std::regex(R"(return(?:\s+(.*))?$)"))) {
            Node node{Node::Type::Return};
            node.expression = match.size() > 1 ? std::string(match[1]) : "";
            currentBlock.push_back(node);
            continue;
        }

        if (line == "break") {
            currentBlock.push_back(Node{Node::Type::Break});
            continue;
        }
        if (line == "continue") {
            currentBlock.push_back(Node{Node::Type::Continue});
            continue;
        }
        if (line == "pass") {
            currentBlock.push_back(Node{Node::Type::Pass});
            continue;
        }

        if (std::regex_match(line, match, std::regex(R"((\w+)\s*=(?!=)\s*(.+)$)"))) {
            Node node{Node::Type::VarDecl};
            node.varName = match[1];
            node.initializer = trim(match[2]);
            if (!node.initializer.empty() && node.initializer.front() == '[' && node.initializer.back() == ']') {
                node.isArray = true;
                const std::string inside = node.initializer.substr(1, node.initializer.size() - 2);
                if (std::regex_search(inside, std::regex(R"(\bfor\b.+\bin\b)"))) {
                    throw std::runtime_error("List comprehensions are not supported");
                }
            }
            node.isDeclaration = false;
            currentBlock.push_back(node);
            continue;
        }

        Node expr{Node::Type::Expr};
        expr.expression = line;
        currentBlock.push_back(expr);
    }

    validatePythonBlocks(roots);
    return roots;
}

void appendCppInlineStatement(std::vector<Node> &block, const std::string &statement) {
    std::string line = trim(stripCppLineComment(statement));
    line = stripTrailingSemicolon(line);
    line = trim(line);
    if (line.empty()) {
        return;
    }

    if (line == "break") {
        block.push_back(Node{Node::Type::Break});
        return;
    }
    if (line == "continue") {
        block.push_back(Node{Node::Type::Continue});
        return;
    }

    std::smatch match;
    if (std::regex_match(line, match, std::regex(R"(return\s*(.*))"))) {
        Node node{Node::Type::Return};
        node.expression = trim(std::string(match[1]));
        block.push_back(node);
        return;
    }

    if ((line.find("std::cout") != std::string::npos || line.find("std::wcout") != std::string::npos) &&
        line.find("<<") != std::string::npos) {
        Node node{Node::Type::Print};
        node.expression = line + ";";
        block.push_back(node);
        return;
    }

    Node expr{Node::Type::Expr};
    expr.expression = line + ";";
    block.push_back(expr);
}

std::vector<Node> parseCpp(const std::string &code) {
    std::vector<Node> roots;
    std::vector<std::vector<Node> *> stack;
    stack.push_back(&roots);

    const auto lines = joinCppLogicalLines(splitLines(code));
    int skipDepth = 0;
    auto braceDelta = [](const std::string &s) {
        int delta = 0;
        for (char c : s) {
            if (c == '{') {
                ++delta;
            } else if (c == '}') {
                --delta;
            }
        }
        return delta;
    };

    for (const auto &rawLine : lines) {
        std::string trimmed = stripCppLineComment(rawLine);
        if (trimmed.empty()) {
            continue;
        }

        if (skipDepth > 0) {
            skipDepth += braceDelta(trimmed);
            if (skipDepth <= 0) {
                skipDepth = 0;
            }
            continue;
        }

        if (trimmed.rfind("template", 0) == 0) {
            continue;
        }

        // Пропускаем служебные функции, которые генерируются статическим режимом Python→C++.
        {
            std::smatch skipMatch;
            if (std::regex_match(trimmed, skipMatch,
                                 std::regex(R"(static(?:\s+inline)?\s+std::string\s+py_to_string\s*\(.*\)\s*\{)"))) {
                const int delta = braceDelta(trimmed);
                if (delta <= 0) {
                    continue;
                }
                skipDepth = delta;
                continue;
            }
        }

        while (!trimmed.empty() && trimmed.front() == '}') {
            if (stack.size() <= 1) {
                throw std::runtime_error("Unbalanced braces in C++ source");
            }
            stack.pop_back();
            trimmed.erase(trimmed.begin());
            trimmed = trim(trimmed);
            if (!trimmed.empty() && trimmed.front() == ';') {
                trimmed.erase(trimmed.begin());
                trimmed = trim(trimmed);
            }
        }

        if (trimmed.empty()) {
            continue;
        }

        if (trimmed.rfind("#include", 0) == 0) {
            continue;
        }

        if (trimmed == "}" || trimmed == "};") {
            if (stack.size() <= 1) {
                throw std::runtime_error("Unbalanced braces in C++ source");
            }
            stack.pop_back();
            continue;
        }

        std::smatch match;
        if (std::regex_match(trimmed, match, std::regex(R"(else\s+if\s*\((.+)\)\s*\{)"))) {
            Node *targetIf = findNearestIf(*stack.back());
            if (!targetIf) {
                throw std::runtime_error("'else if' without matching 'if'");
            }
            Node elifNode{Node::Type::If};
            elifNode.expression = match[1];
            targetIf->elifs.push_back(elifNode);
            stack.push_back(&targetIf->elifs.back().body);
            continue;
        }

        if (std::regex_match(trimmed, match, std::regex(R"(else\s+if\s*\((.+)\)\s*(.+);)"))) {
            Node *targetIf = findNearestIf(*stack.back());
            if (!targetIf) {
                throw std::runtime_error("'else if' without matching 'if'");
            }
            Node elifNode{Node::Type::If};
            elifNode.expression = match[1];
            appendCppInlineStatement(elifNode.body, trim(std::string(match[2])) + ";");
            targetIf->elifs.push_back(std::move(elifNode));
            continue;
        }

        if (std::regex_match(trimmed, match, std::regex(R"(else\s*\{)"))) {
            Node *targetIf = findNearestIf(*stack.back());
            if (!targetIf) {
                throw std::runtime_error("'else' without matching 'if'");
            }
            stack.push_back(&targetIf->elseBody);
            continue;
        }

        if (std::regex_match(trimmed, match, std::regex(R"(else\s*(.+);)"))) {
            Node *targetIf = findNearestIf(*stack.back());
            if (!targetIf) {
                throw std::runtime_error("'else' without matching 'if'");
            }
            appendCppInlineStatement(targetIf->elseBody, trim(std::string(match[1])) + ";");
            continue;
        }

        if (std::regex_match(trimmed, match, std::regex(R"(if\s*\((.+)\)\s*\{)"))) {
            Node node{Node::Type::If};
            node.expression = match[1];
            stack.back()->push_back(node);
            stack.push_back(&stack.back()->back().body);
            continue;
        }

        if (std::regex_match(trimmed, match, std::regex(R"(if\s*\((.+)\)\s*(.+);)"))) {
            Node node{Node::Type::If};
            node.expression = match[1];
            appendCppInlineStatement(node.body, trim(std::string(match[2])) + ";");
            stack.back()->push_back(std::move(node));
            continue;
        }

        if (std::regex_match(
                trimmed, match,
                std::regex(
                    R"((?:(?:static|inline|constexpr)\s+)*(\w[\w\s:<>,*&]+)\s+(\w+)\s*\(([^)]*)\)\s*(const)?\s*(?:noexcept\s*)?\{)"))) {
            Node fn{Node::Type::Function};
            fn.returnType = trim(match[1]);
            fn.name = match[2];
            const std::string params = trim(match[3]);
            if (!params.empty()) {
                std::stringstream ps(params);
                std::string param;
                while (std::getline(ps, param, ',')) {
                    fn.params.push_back(trim(param));
                }
            }
            stack.back()->push_back(fn);
            stack.push_back(&stack.back()->back().body);
            continue;
        }

        if (std::regex_match(trimmed, match,
                             std::regex(R"(for\s*\(\s*(.*?)\s*;\s*(.*?)\s*;\s*(.*?)\s*\)\s*\{)"))) {
            Node node{Node::Type::For};
            node.forStyle = Node::ForStyle::Classic;
            node.init = trim(match[1]);
            node.condition = trim(match[2]);
            node.increment = trim(match[3]);
            stack.back()->push_back(node);
            stack.push_back(&stack.back()->back().body);
            continue;
        }

        if (std::regex_match(trimmed, match, std::regex(R"(for\s*\(\s*(.+)\s*:\s*(.+)\)\s*\{)"))) {
            Node node{Node::Type::For};
            node.forStyle = Node::ForStyle::Iterable;
            node.name = extractCppParamName(trim(std::string(match[1])));
            node.expression = trim(match[2]);
            stack.back()->push_back(node);
            stack.push_back(&stack.back()->back().body);
            continue;
        }

        if (std::regex_match(trimmed, match, std::regex(R"(while\s*\((.+)\)\s*\{)"))) {
            Node node{Node::Type::While};
            node.expression = match[1];
            stack.back()->push_back(node);
            stack.push_back(&stack.back()->back().body);
            continue;
        }

        if (std::regex_match(trimmed, match,
                             std::regex(R"((std::vector<.+>)\s+(\w+)\s*=\s*\{(.*)\};)"))) {
            Node node{Node::Type::VarDecl};
            node.varType = trim(match[1]);
            node.varName = match[2];
            node.initializer = trim(match[3]);
            node.isArray = true;
            stack.back()->push_back(node);
            continue;
        }

        if (std::regex_match(trimmed, match,
                             std::regex(R"((\w[\w:<>]*)\s+(\w+)\s*\[(.*?)\]\s*=\s*\{(.+)\};)"))) {
            Node node{Node::Type::VarDecl};
            node.varType = trim(match[1]);
            node.varName = match[2];
            node.initializer = trim(match[4]);
            node.isArray = true;
            stack.back()->push_back(node);
            continue;
        }

        if (std::regex_match(trimmed, match,
                             std::regex(R"((\w[\w:<>*&\s]+?)\s+(\w+)\s*=\s*(.+);)"))) {
            Node node{Node::Type::VarDecl};
            node.varType = trim(match[1]);
            node.varName = match[2];
            node.initializer = trim(match[3]);
            node.isArray = false;
            stack.back()->push_back(node);
            continue;
        }

        if (std::regex_match(trimmed, match, std::regex(R"(return\s*(.*);)"))) {
            Node node{Node::Type::Return};
            node.expression = match[1];
            stack.back()->push_back(node);
            continue;
        }

        if (trimmed == "break;") {
            stack.back()->push_back(Node{Node::Type::Break});
            continue;
        }
        if (trimmed == "continue;") {
            stack.back()->push_back(Node{Node::Type::Continue});
            continue;
        }

        if (std::regex_match(trimmed, match, std::regex(R"((std::vector<.+>)\s+(\w+)\s*;)"))) {
            Node node{Node::Type::VarDecl};
            node.varType = trim(match[1]);
            node.varName = match[2];
            node.initializer.clear();
            node.isArray = true;
            stack.back()->push_back(node);
            continue;
        }

        if (std::regex_match(trimmed, match, std::regex(R"((\w[\w:<>*&\s]+?)\s+(\w+)\s*\((.*)\)\s*;)"))) {
            Node node{Node::Type::VarDecl};
            node.varType = trim(match[1]);
            node.varName = match[2];
            node.initializer = trim(match[3]);
            node.isArray = false;
            stack.back()->push_back(node);
            continue;
        }

        if (std::regex_match(trimmed, match, std::regex(R"((\w[\w:<>*&\s]+?)\s+(.+)\s*;)"))) {
            const std::string type = trim(match[1]);
            const std::string vars = trim(match[2]);
            if (!vars.empty() && vars.find('=') == std::string::npos && vars.find('(') == std::string::npos &&
                vars.find(')') == std::string::npos &&
                std::regex_match(vars, std::regex(R"((?:[*&]*\s*[A-Za-z_]\w*(?:\s*\[[^\]]*\])?\s*)(?:,\s*[*&]*\s*[A-Za-z_]\w*(?:\s*\[[^\]]*\])?\s*)*)"))) {
                std::stringstream vs(vars);
                std::string part;
                while (std::getline(vs, part, ',')) {
                    const std::string token = trim(part);
                    if (token.empty()) {
                        continue;
                    }
                    std::smatch vm;
                    if (!std::regex_search(token, vm, std::regex(R"(([A-Za-z_]\w*)\s*(?:\[[^\]]*\])?\s*$)"))) {
                        continue;
                    }
                    Node node{Node::Type::VarDecl};
                    node.varType = type;
                    node.varName = std::string(vm[1]);
                    node.initializer.clear();
                    node.isArray = false;
                    stack.back()->push_back(node);
                }
                continue;
            }
        }

        if ((trimmed.find("std::cout") != std::string::npos || trimmed.find("std::wcout") != std::string::npos) &&
            trimmed.find("<<") != std::string::npos) {
            Node node{Node::Type::Print};
            node.expression = trimmed;
            stack.back()->push_back(node);
            continue;
        }

        // Общая обработка блоков: держим баланс `{}` даже для конструкций, которые мы не парсим
        // (например, структуры/классы/служебный код в сгенерированном выводе).
        if (!trimmed.empty() && trimmed.back() == '{') {
            Node node{Node::Type::Expr};
            node.expression = trimmed;
            stack.back()->push_back(node);
            stack.push_back(&stack.back()->back().body);
            continue;
        }

        Node expr{Node::Type::Expr};
        expr.expression = trimmed;
        stack.back()->push_back(expr);
    }

    if (stack.size() != 1) {
        throw std::runtime_error("Unbalanced braces in C++ source");
    }

    return roots;
}

namespace {

void emitIndented(std::ostringstream &out, int indent, const std::string &line) {
    for (int i = 0; i < indent; ++i) {
        out << ' ';
    }
    out << line << '\n';
}

} // анонимное пространство имён

namespace {

enum class InitKind { Unknown, Int, Double, String, List, Bool, NoneValue };

InitKind classifyPythonInitializer(const Node &node) {
    if (node.type != Node::Type::VarDecl) {
        return InitKind::Unknown;
    }
    if (node.isArray) {
        return InitKind::List;
    }
    const std::string t = trim(node.initializer);
    if (t == "True" || t == "False") {
        return InitKind::Bool;
    }
    if (t == "None") {
        return InitKind::NoneValue;
    }
    if (isPythonFStringLiteral(t)) {
        return InitKind::String;
    }
    if (t.size() >= 2 && ((t.front() == '"' && t.back() == '"') || (t.front() == '\'' && t.back() == '\''))) {
        return InitKind::String;
    }
    if (std::regex_match(t, std::regex(R"(-?\d+)"))) {
        return InitKind::Int;
    }
    if (std::regex_match(t, std::regex(R"(-?\d+(?:\.\d+)?)"))) {
        return InitKind::Double;
    }
    return InitKind::Unknown;
}

struct StaticFunctionInfo {
    std::vector<std::string> paramTypes;
    std::string returnType; // пусто => выбор auto/void делается в другом месте
};

bool isStringLiteral(const std::string &t) {
    const std::string s = trim(t);
    return s.size() >= 2 && ((s.front() == '"' && s.back() == '"') || (s.front() == '\'' && s.back() == '\''));
}

InitKind classifyPythonExprKind(const std::string &expr) {
    const std::string t = trim(expr);
    if (t.empty()) {
        return InitKind::Unknown;
    }
    if (t == "True" || t == "False") {
        return InitKind::Bool;
    }
    if (t == "None") {
        return InitKind::NoneValue;
    }
    if (isPythonFStringLiteral(t)) {
        return InitKind::String;
    }
    if (isStringLiteral(t)) {
        return InitKind::String;
    }
    if (!t.empty() && t.front() == '[' && t.back() == ']') {
        return InitKind::List;
    }
    if (std::regex_match(t, std::regex(R"(-?\d+)"))) {
        return InitKind::Int;
    }
    if (std::regex_match(t, std::regex(R"(-?\d+(?:\.\d+)?)"))) {
        return InitKind::Double;
    }
    return InitKind::Unknown;
}

std::string stripOuterParens(std::string text) {
    text = trim(text);
    while (text.size() >= 2 && text.front() == '(' && text.back() == ')') {
        int depth = 0;
        bool ok = true;
        for (std::size_t i = 0; i < text.size(); ++i) {
            const char c = text[i];
            if (c == '(') {
                ++depth;
            } else if (c == ')') {
                --depth;
                if (depth == 0 && i + 1 < text.size()) {
                    ok = false;
                    break;
                }
            }
        }
        if (!ok || depth != 0) {
            break;
        }
        text = trim(text.substr(1, text.size() - 2));
    }
    return text;
}

bool isSimplePythonCall(const std::string &expr, const std::string &name, std::string &arg) {
    std::smatch match;
    const std::string pattern = "^\\s*" + name + "\\s*\\((.*)\\)\\s*$";
    if (std::regex_match(expr, match, std::regex(pattern))) {
        arg = trim(std::string(match[1]));
        return true;
    }
    return false;
}

bool splitTopLevelBinaryOp(const std::string &expr, const std::string &ops, std::string &left, char &op,
                           std::string &right) {
    int parens = 0;
    int brackets = 0;
    int braces = 0;
    bool inSingle = false;
    bool inDouble = false;
    bool escaped = false;

    for (std::size_t i = expr.size(); i-- > 0;) {
        const char c = expr[i];
        if (escaped) {
            escaped = false;
            continue;
        }
        if (c == '\\') {
            escaped = true;
            continue;
        }
        if (!inDouble && c == '\'') {
            inSingle = !inSingle;
            continue;
        }
        if (!inSingle && c == '"') {
            inDouble = !inDouble;
            continue;
        }
        if (inSingle || inDouble) {
            continue;
        }
        if (c == ')') {
            ++parens;
            continue;
        }
        if (c == '(') {
            --parens;
            continue;
        }
        if (c == ']') {
            ++brackets;
            continue;
        }
        if (c == '[') {
            --brackets;
            continue;
        }
        if (c == '}') {
            ++braces;
            continue;
        }
        if (c == '{') {
            --braces;
            continue;
        }
        if (parens != 0 || brackets != 0 || braces != 0) {
            continue;
        }
        if (ops.find(c) == std::string::npos) {
            continue;
        }
        if (i > 0 && (expr[i - 1] == '=' || expr[i - 1] == '!' || expr[i - 1] == '<' || expr[i - 1] == '>' ||
                      expr[i - 1] == '+' || expr[i - 1] == '-' || expr[i - 1] == '*' || expr[i - 1] == '/')) {
            continue;
        }
        if (i + 1 < expr.size() && expr[i + 1] == '=') {
            continue;
        }
        std::size_t j = i;
        while (j > 0 && std::isspace(static_cast<unsigned char>(expr[j - 1]))) {
            --j;
        }
        if (j == 0) {
            continue;
        }
        left = trim(expr.substr(0, i));
        right = trim(expr.substr(i + 1));
        op = c;
        return true;
    }
    return false;
}

bool isNumericType(const std::string &t) {
    return t == "int" || t == "double";
}

bool isStringType(const std::string &t) {
    return t == "std::string";
}

std::string inferScalarTypeWithContext(const std::string &expr, const std::unordered_map<std::string, std::string> &types) {
    std::string t = stripOuterParens(expr);
    if (t.empty()) {
        return "auto";
    }
    if (isPythonFStringLiteral(t)) {
        return "std::string";
    }
    if (t == "True" || t == "False") {
        return "bool";
    }
    if (isStringLiteral(t)) {
        return "std::string";
    }
    if (std::regex_match(t, std::regex(R"(-?\d+)"))) {
        return "int";
    }
    if (std::regex_match(t, std::regex(R"(-?\d+(?:\.\d+)?)"))) {
        return "double";
    }

    std::string arg;
    if (isSimplePythonCall(t, "float", arg)) {
        return "double";
    }
    if (isSimplePythonCall(t, "int", arg)) {
        return "int";
    }
    if (isSimplePythonCall(t, "str", arg) || isSimplePythonCall(t, "input", arg)) {
        return "std::string";
    }

    if (std::regex_match(t, std::regex(R"([A-Za-z_]\w*)"))) {
        const auto it = types.find(t);
        if (it != types.end()) {
            if (it->second.rfind("std::vector", 0) == 0 || it->second == "List") {
                return "auto";
            }
            return it->second.empty() ? "auto" : it->second;
        }
    }

    std::string left;
    std::string right;
    char op = 0;
    if (splitTopLevelBinaryOp(t, "+-", left, op, right) || splitTopLevelBinaryOp(t, "*/", left, op, right)) {
        const std::string lt = inferScalarTypeWithContext(left, types);
        const std::string rt = inferScalarTypeWithContext(right, types);
        if (op == '+') {
            if (isStringType(lt) || isStringType(rt)) {
                return "std::string";
            }
            if (lt == "double" || rt == "double") {
                return "double";
            }
            if (lt == "int" && rt == "int") {
                return "int";
            }
        } else if (op == '/' ) {
            if (isNumericType(lt) || isNumericType(rt)) {
                return "double";
            }
        } else {
            if (lt == "double" || rt == "double") {
                return "double";
            }
            if (lt == "int" && rt == "int") {
                return "int";
            }
        }
    }

    return "auto";
}

std::string cppTypeForKind(const std::string &expr, InitKind kind) {
    switch (kind) {
    case InitKind::Bool:
        return "bool";
    case InitKind::NoneValue:
        return {}; // невозможно представить статически
    case InitKind::String:
        return "std::string";
    case InitKind::Int:
        return "int";
    case InitKind::Double:
        return "double";
    case InitKind::List: {
        std::string contents = trim(expr);
        if (!contents.empty() && contents.front() == '[' && contents.back() == ']') {
            contents = contents.substr(1, contents.size() - 2);
        }
        // Разбиваем элементы на верхнем уровне и пытаемся вывести тип (int/double/std::string) через регулярные выражения.
        const auto items = splitTopLevelArgs(contents);
        bool anyInt = false;
        bool anyDouble = false;
        bool anyString = false;
        bool anyBool = false;
        bool anyOther = false;

        for (const auto &item : items) {
            const auto k = classifyPythonExprKind(item);
            if (k == InitKind::Int) {
                anyInt = true;
            } else if (k == InitKind::Double) {
                anyDouble = true;
            } else if (k == InitKind::String) {
                anyString = true;
            } else if (k == InitKind::Bool) {
                anyBool = true;
            } else {
                anyOther = true;
            }
        }

        if (anyOther) {
            return {}; // нельзя статически вывести тип
        }
        if (anyString && (anyInt || anyDouble || anyBool)) {
            return {};
        }
        if (anyBool && (anyInt || anyDouble || anyString)) {
            return {};
        }
        if (anyString) {
            return "std::vector<std::string>";
        }
        if (anyBool) {
            return "std::vector<bool>";
        }
        if (anyDouble) {
            return "std::vector<double>";
        }
        if (anyInt) {
            return "std::vector<int>";
        }
        return "std::vector<int>";
    }
    case InitKind::Unknown:
        return {};
    }
    return {};
}

bool parseSimpleCall(const std::string &text, std::string &nameOut, std::string &argsOut) {
    std::smatch m;
    const std::string t = trim(text);
    if (std::regex_match(t, m, std::regex(R"(^(\w+)\s*\((.*)\)\s*$)"))) {
        nameOut = std::string(m[1]);
        argsOut = std::string(m[2]);
        return true;
    }
    return false;
}

// Собираем известные "виды" инициализаторов переменных в блоке (по возможности: только литералы/списки/True/False/None).
void collectKnownVarKinds(const std::vector<Node> &block, std::unordered_map<std::string, InitKind> &out) {
    for (const auto &n : block) {
        if (n.type == Node::Type::VarDecl) {
            const auto k = classifyPythonInitializer(n);
            if (k != InitKind::Unknown) {
                out[n.varName] = k;
            }
        }
        collectKnownVarKinds(n.body, out);
        for (const auto &e : n.elifs) {
            collectKnownVarKinds(e.body, out);
        }
        collectKnownVarKinds(n.elseBody, out);
    }
}

// Выводим статические типы параметров/возврата функции по местам вызова + очевидным литералам в возврате.
std::unordered_map<std::string, StaticFunctionInfo> inferStaticFunctions(const std::vector<Node> &nodes,
                                                                         bool &needsDynamic) {
    needsDynamic = false;
    std::unordered_map<std::string, StaticFunctionInfo> result;

    // Для каждой функции собираем множество "видов" аргументов по позициям.
    std::unordered_map<std::string, std::vector<std::unordered_set<InitKind>>> paramKinds;

    // Известные виды переменных по идентификаторам (верхний уровень и вложенные, по возможности).
    std::unordered_map<std::string, InitKind> knownVars;
    collectKnownVarKinds(nodes, knownVars);

    // Ищем места вызова в Expr/Print (когда выражение похоже на `f(...)`).
    std::function<void(const std::vector<Node> &)> walkCalls = [&](const std::vector<Node> &block) {
        for (const auto &n : block) {
            if (n.type == Node::Type::Expr || n.type == Node::Type::Print) {
                std::string callName;
                std::string callArgs;
                if (parseSimpleCall(n.type == Node::Type::Expr ? n.expression : n.expression, callName, callArgs)) {
                    const auto args = splitTopLevelArgs(callArgs);
                    auto &vec = paramKinds[callName];
                    if (vec.size() < args.size()) {
                        vec.resize(args.size());
                    }
                    for (std::size_t i = 0; i < args.size(); ++i) {
                        const std::string a = trim(args[i]);
                        InitKind k = classifyPythonExprKind(a);
                        if (k == InitKind::Unknown && std::regex_match(a, std::regex(R"([A-Za-z_]\w*)"))) {
                            const auto it = knownVars.find(a);
                            if (it != knownVars.end()) {
                                k = it->second;
                            }
                        }
                        vec[i].insert(k);
                    }
                }
            }
            walkCalls(n.body);
            for (const auto &e : n.elifs) {
                walkCalls(e.body);
            }
            walkCalls(n.elseBody);
        }
    };
    walkCalls(nodes);

    // Собираем информацию из определений функций.
    std::function<void(const std::vector<Node> &)> walkFns = [&](const std::vector<Node> &block) {
        for (const auto &n : block) {
            if (n.type == Node::Type::Function) {
                StaticFunctionInfo info;
                info.paramTypes.reserve(n.params.size());

                const auto it = paramKinds.find(n.name);
                // Если в Python были явные аннотации типов, используем их в приоритете.
                if (!n.paramTypeHints.empty() && n.paramTypeHints.size() == n.params.size()) {
                    bool allHints = true;
                    for (const auto &t : n.paramTypeHints) {
                        if (trim(t).empty()) {
                            allHints = false;
                            break;
                        }
                    }
                    if (allHints) {
                        info.paramTypes = n.paramTypeHints;
                    }
                }
                if (!trim(n.returnType).empty()) {
                    info.returnType = trim(n.returnType);
                }
                // Типизация параметров — по возможности. Если вывести тип нельзя (или вызовы "смешанные"),
                // в статическом режиме можно сгенерировать C++17 шаблон функции.
                if (info.paramTypes.empty() && !n.params.empty() && it != paramKinds.end() && it->second.size() >= n.params.size()) {
                    bool allTyped = true;
                    for (std::size_t i = 0; i < n.params.size(); ++i) {
                        const auto &kset = it->second[i];
                        if (kset.count(InitKind::NoneValue) > 0) {
                            needsDynamic = true;
                            allTyped = false;
                            break;
                        }
                        std::unordered_set<InitKind> cleaned = kset;
                        if (cleaned.size() > 1) {
                            cleaned.erase(InitKind::Unknown);
                        }
                        // Разрешаем смешение int+double => double.
                        const bool hasInt = cleaned.count(InitKind::Int) > 0;
                        const bool hasDouble = cleaned.count(InitKind::Double) > 0;
                        if (cleaned.size() == 0) {
                            allTyped = false;
                            break;
                        }
                        if ((hasInt || hasDouble) && cleaned.size() <= 2 && cleaned.count(InitKind::String) == 0 &&
                            cleaned.count(InitKind::Bool) == 0 && cleaned.count(InitKind::List) == 0 &&
                            cleaned.count(InitKind::Unknown) == 0) {
                            info.paramTypes.push_back(hasDouble ? "double" : "int");
                            continue;
                        }
                        if (cleaned.size() == 1) {
                            const InitKind kind = *cleaned.begin();
                            if (kind == InitKind::List) {
                                allTyped = false;
                                break;
                            }
                            const std::string cppType = cppTypeForKind("", kind);
                            if (!cppType.empty()) {
                                info.paramTypes.push_back(cppType);
                                continue;
                            }
                        }
                        allTyped = false;
                        break;
                    }
                    if (!allTyped) {
                        info.paramTypes.clear();
                    }
                }

                // Выводим тип возврата по очевидным литералам.
                bool hasBareReturn = false;
                bool hasValueReturn = false;
                std::unordered_set<InitKind> returnKinds;
                std::function<void(const std::vector<Node> &)> walkReturns = [&](const std::vector<Node> &b) {
                    for (const auto &rn : b) {
                        if (rn.type == Node::Type::Return) {
                            if (trim(rn.expression).empty()) {
                                hasBareReturn = true;
                            } else {
                                hasValueReturn = true;
                            }
                            const auto k = classifyPythonExprKind(rn.expression);
                            if (k != InitKind::Unknown) {
                                returnKinds.insert(k);
                            }
                        }
                        walkReturns(rn.body);
                        for (const auto &e : rn.elifs) {
                            walkReturns(e.body);
                        }
                        walkReturns(rn.elseBody);
                    }
                };
                walkReturns(n.body);
                if (hasValueReturn && !allPathsReturnValue(n.body)) {
                    needsDynamic = true;
                }
                if (hasBareReturn && hasValueReturn) {
                    needsDynamic = true;
                }
                if (returnKinds.count(InitKind::NoneValue) > 0) {
                    needsDynamic = true;
                }
                if (returnKinds.size() > 1) {
                    // Разрешаем расширение чисел: int+double -> double.
                    const bool onlyNumeric = (returnKinds.count(InitKind::String) == 0 && returnKinds.count(InitKind::Bool) == 0 &&
                                              returnKinds.count(InitKind::List) == 0 && returnKinds.count(InitKind::NoneValue) == 0);
                    const bool hasInt = returnKinds.count(InitKind::Int) > 0;
                    const bool hasDouble = returnKinds.count(InitKind::Double) > 0;
                    if (onlyNumeric && hasInt && hasDouble && returnKinds.size() == 2) {
                        info.returnType = "double";
                    } else {
                        needsDynamic = true;
                    }
                } else if (returnKinds.size() == 1) {
                    const auto kind = *returnKinds.begin();
                    if (kind == InitKind::String) {
                        info.returnType = "std::string";
                    } else if (kind == InitKind::Bool) {
                        info.returnType = "bool";
                    } else if (kind == InitKind::Int) {
                        info.returnType = "int";
                    } else if (kind == InitKind::Double) {
                        info.returnType = "double";
                    }
                }

                result[n.name] = info;
                walkFns(n.body);
            } else {
                walkFns(n.body);
                for (const auto &e : n.elifs) {
                    walkFns(e.body);
                }
                walkFns(n.elseBody);
            }
        }
    };
    walkFns(nodes);

    return result;
}

bool needsDynamicValueForPythonToCpp(const std::vector<Node> &nodes) {
    // Динамический режим нужен, если:
    // - переменной присваиваются несовместимые виды (строка/число/список/True/False/None)
    // - функцию с параметрами нельзя корректно типизировать по местам вызова
    auto hasComplexPythonFunction = [&](const Node &fn) {
        for (const auto &p : fn.params) {
            const std::string t = trim(p);
            if (t.rfind("**", 0) == 0 || t.rfind("*", 0) == 0) {
                return true;
            }
            if (t.find(':') != std::string::npos || t.find('=') != std::string::npos) {
                return true;
            }
        }
        return false;
    };

    // Решаем про динамический режим по типам переменных/списков и "сложным" сигнатурам Python-функций.
    bool dynamicFromVars = false;
    {
        std::unordered_map<std::string, std::unordered_set<InitKind>> scalarKinds;
        std::unordered_map<std::string, std::unordered_set<InitKind>> listElemKinds;

        auto listElementKind = [&](const std::string &init, bool &ok) -> InitKind {
            ok = true;
            std::string contents = trim(init);
            if (!contents.empty() && contents.front() == '[' && contents.back() == ']') {
                contents = contents.substr(1, contents.size() - 2);
            }
            const auto items = splitTopLevelArgs(contents);
            std::unordered_set<InitKind> kinds;
            for (const auto &item : items) {
                const auto k = classifyPythonExprKind(item);
                // Сложные элементы (вложенные списки/None/непонятные выражения) не требуют
                // включать "полный" dynamic-режим: это можно обработать частично через Value.
                if (k == InitKind::Unknown || k == InitKind::NoneValue || k == InitKind::List) {
                    return InitKind::Unknown;
                }
                kinds.insert(k);
            }
            // Унифицируем числа: int+double.
            const bool hasInt = kinds.count(InitKind::Int) > 0;
            const bool hasDouble = kinds.count(InitKind::Double) > 0;
            if ((hasInt || hasDouble) && kinds.size() <= 2 && kinds.count(InitKind::String) == 0 && kinds.count(InitKind::Bool) == 0) {
                return hasDouble ? InitKind::Double : InitKind::Int;
            }
            if (kinds.size() == 1) {
                return *kinds.begin();
            }
            return InitKind::Unknown;
        };

        auto scalarKindCompatible = [&](const std::unordered_set<InitKind> &kinds) {
            if (kinds.count(InitKind::NoneValue) > 0) {
                return false;
            }
            std::unordered_set<InitKind> cleaned = kinds;
            if (cleaned.size() > 1) {
                cleaned.erase(InitKind::Unknown);
            }
            const bool hasInt = cleaned.count(InitKind::Int) > 0;
            const bool hasDouble = cleaned.count(InitKind::Double) > 0;
            if ((hasInt || hasDouble) && cleaned.size() <= 2 && cleaned.count(InitKind::String) == 0 && cleaned.count(InitKind::Bool) == 0 &&
                cleaned.count(InitKind::List) == 0 && cleaned.count(InitKind::Unknown) == 0) {
                return true;
            }
            return cleaned.size() <= 1;
        };

        auto listKindCompatible = [&](const std::unordered_set<InitKind> &kinds) {
            if (kinds.count(InitKind::NoneValue) > 0) {
                return false;
            }
            std::unordered_set<InitKind> cleaned = kinds;
            if (cleaned.size() > 1) {
                cleaned.erase(InitKind::Unknown);
            }
            const bool hasInt = cleaned.count(InitKind::Int) > 0;
            const bool hasDouble = cleaned.count(InitKind::Double) > 0;
            if ((hasInt || hasDouble) && cleaned.size() <= 2 && cleaned.count(InitKind::String) == 0 && cleaned.count(InitKind::Bool) == 0 &&
                cleaned.count(InitKind::List) == 0 && cleaned.count(InitKind::Unknown) == 0) {
                return true;
            }
            return cleaned.size() <= 1;
        };

        std::function<void(const std::vector<Node> &)> walk = [&](const std::vector<Node> &block) {
            for (const auto &n : block) {
                if (n.type == Node::Type::Function) {
                    if (hasComplexPythonFunction(n)) {
                        dynamicFromVars = true;
                        return;
                    }
                    walk(n.body);
                    if (dynamicFromVars) {
                        return;
                    }
                    continue;
                }
                if (n.type == Node::Type::VarDecl) {
                    if (n.isArray) {
                        bool ok = false;
                        const auto k = listElementKind(n.initializer, ok);
                        if (!ok) {
                            dynamicFromVars = true;
                            return;
                        }
                        auto &set = listElemKinds[n.varName];
                        set.insert(k);
                        if (!listKindCompatible(set)) {
                            dynamicFromVars = true;
                            return;
                        }
                    } else {
                        const auto k = classifyPythonInitializer(n);
                        if (k != InitKind::Unknown) {
                            auto &set = scalarKinds[n.varName];
                            set.insert(k);
                            if (!scalarKindCompatible(set)) {
                                dynamicFromVars = true;
                                return;
                            }
                        }
                    }
                }
                walk(n.body);
                for (const auto &e : n.elifs) {
                    walk(e.body);
                }
                walk(n.elseBody);
                if (dynamicFromVars) {
                    return;
                }
            }
        };
        walk(nodes);
    }
    if (dynamicFromVars) {
        return true;
    }

    bool needsDynamicFromFns = false;
    (void)inferStaticFunctions(nodes, needsDynamicFromFns);
    return needsDynamicFromFns;
}

} // анонимное пространство имён

static std::string generateCppDynamic(const std::vector<Node> &nodes) {
    std::ostringstream out;
    const auto listVars = collectListVars(nodes);
    const auto charVars = collectCharIterVars(nodes, listVars);
    const bool needsInput = hasPythonCallUsage(nodes, "input");
    const bool needsFloat = hasPythonCallUsage(nodes, "float");
    const bool needsInt = hasPythonCallUsage(nodes, "int");
    const bool needsPyToString = hasPythonFStringUsage(nodes) || hasPythonCallUsage(nodes, "str");
    const bool needsListHelper = !listVars.empty() && (hasListAppendOrClear(nodes) || hasListTruthinessUsage(nodes, listVars));
    const bool needsSplit = hasPythonSplitUsage(nodes);
    const bool needsLen = hasPythonLenUsage(nodes);
    const bool useWideStrings = hasNonAsciiStringLiteralUsage(nodes);

    const std::string stringType = useWideStrings ? "std::wstring" : "std::string";
    const std::string charPtrType = useWideStrings ? "const wchar_t*" : "const char*";
    const std::string ostringstreamType = useWideStrings ? "std::wostringstream" : "std::ostringstream";
    const std::string ostreamType = useWideStrings ? "std::wostream" : "std::ostream";
    const std::string coutName = useWideStrings ? "std::wcout" : "std::cout";
    const std::string cinName = useWideStrings ? "std::wcin" : "std::cin";
    const std::string toStringFn = useWideStrings ? "std::to_wstring" : "std::to_string";
    const std::string noneLiteral = useWideStrings ? "L\"None\"" : "\"None\"";
    const std::string trueLiteral = useWideStrings ? "L\"True\"" : "\"True\"";
    const std::string falseLiteral = useWideStrings ? "L\"False\"" : "\"False\"";
    const std::string listOpenLiteral = useWideStrings ? "L\"[\"" : "\"[\"";
    const std::string listSepLiteral = useWideStrings ? "L\", \"" : "\", \"";
    const std::string listCloseLiteral = useWideStrings ? "L\"]\"" : "\"]\"";
    const std::string spaceLiteral = useWideStrings ? "L\" \"" : "\" \"";

    out << "#include <iostream>\n";
    out << "#include <string>\n";
    out << "#include <vector>\n\n";
    if (useWideStrings) {
        out << "#include <io.h>\n";
        out << "#include <fcntl.h>\n\n";
    }
    out << "#include <cstdint>\n";
    out << "#include <sstream>\n";
    out << "#include <stdexcept>\n";
    out << "#include <variant>\n\n";
    if (useWideStrings) {
        out << "#include <io.h>\n";
        out << "#include <fcntl.h>\n\n";
    }

    out << "struct Value {\n";
    out << "    using List = std::vector<Value>;\n";
    out << "    using Storage = std::variant<std::monostate, bool, std::int64_t, double, " << stringType << ", List>;\n";
    out << "    Storage v;\n";
    out << "    Value() : v(std::monostate{}) {}\n";
    out << "    Value(bool b) : v(b) {}\n";
    out << "    Value(int i) : v(static_cast<std::int64_t>(i)) {}\n";
    out << "    Value(std::int64_t i) : v(i) {}\n";
    out << "    Value(double d) : v(d) {}\n";
    out << "    Value(" << charPtrType << " s) : v(" << stringType << "(s)) {}\n";
    out << "    Value(" << stringType << " s) : v(std::move(s)) {}\n";
    out << "    Value(List list) : v(std::move(list)) {}\n";
    out << "};\n\n";
    out << "using List = Value::List;\n\n";

    out << "static inline " << stringType << " to_string_value(const Value& x) {\n";
    out << "    struct Visitor {\n";
    out << "        " << stringType << " operator()(std::monostate) const { return " << noneLiteral << "; }\n";
    out << "        " << stringType << " operator()(bool b) const { return b ? " << trueLiteral << " : " << falseLiteral << "; }\n";
    out << "        " << stringType << " operator()(std::int64_t i) const { return " << toStringFn << "(i); }\n";
    out << "        " << stringType << " operator()(double d) const {\n";
    out << "            " << ostringstreamType << " ss; ss << d; return ss.str();\n";
    out << "        }\n";
    out << "        " << stringType << " operator()(const " << stringType << "& s) const { return s; }\n";
    out << "        " << stringType << " operator()(const List& list) const {\n";
    out << "            " << ostringstreamType << " ss; ss << " << listOpenLiteral << ";\n";
    out << "            for (std::size_t i = 0; i < list.size(); ++i) {\n";
    out << "                if (i) ss << " << listSepLiteral << ";\n";
    out << "                ss << to_string_value(list[i]);\n";
    out << "            }\n";
    out << "            ss << " << listCloseLiteral << ";\n";
    out << "            return ss.str();\n";
    out << "        }\n";
    out << "    };\n";
    out << "    return std::visit(Visitor{}, x.v);\n";
    out << "}\n\n";

    out << "static inline bool is_number(const Value& x) {\n";
    out << "    return std::holds_alternative<std::int64_t>(x.v) || std::holds_alternative<double>(x.v);\n";
    out << "}\n\n";

    out << "static inline double as_double(const Value& x) {\n";
    out << "    if (std::holds_alternative<double>(x.v)) return std::get<double>(x.v);\n";
    out << "    if (std::holds_alternative<std::int64_t>(x.v)) return static_cast<double>(std::get<std::int64_t>(x.v));\n";
    out << "    throw std::runtime_error(\"Value is not numeric\");\n";
    out << "}\n\n";

    out << "static inline Value operator+(const Value& a, const Value& b) {\n";
    out << "    if (is_number(a) && is_number(b)) {\n";
    out << "        if (std::holds_alternative<double>(a.v) || std::holds_alternative<double>(b.v)) {\n";
    out << "            return Value(as_double(a) + as_double(b));\n";
    out << "        }\n";
    out << "        return Value(std::get<std::int64_t>(a.v) + std::get<std::int64_t>(b.v));\n";
    out << "    }\n";
    out << "    if (std::holds_alternative<" << stringType << ">(a.v) || std::holds_alternative<" << stringType << ">(b.v)) {\n";
    out << "        return Value(to_string_value(a) + to_string_value(b));\n";
    out << "    }\n";
    out << "    throw std::runtime_error(\"Unsupported types for +\");\n";
    out << "}\n\n";

    out << "static inline bool operator==(const Value& a, const Value& b) {\n";
    out << "    if (is_number(a) && is_number(b)) return as_double(a) == as_double(b);\n";
    out << "    if (std::holds_alternative<bool>(a.v) && std::holds_alternative<bool>(b.v)) return std::get<bool>(a.v) == std::get<bool>(b.v);\n";
    out << "    if (std::holds_alternative<" << stringType << ">(a.v) && std::holds_alternative<" << stringType
        << ">(b.v)) return std::get<" << stringType << ">(a.v) == std::get<" << stringType << ">(b.v);\n";
    out << "    if (std::holds_alternative<List>(a.v) && std::holds_alternative<List>(b.v)) return to_string_value(a) == to_string_value(b);\n";
    out << "    if (std::holds_alternative<std::monostate>(a.v) && std::holds_alternative<std::monostate>(b.v)) return true;\n";
    out << "    return false;\n";
    out << "}\n\n";

    out << "static inline " << ostreamType << "& operator<<(" << ostreamType << "& os, const Value& x) {\n";
    out << "    os << to_string_value(x);\n";
    out << "    return os;\n";
    out << "}\n\n";

    out << "static const bool True = true;\n";
    out << "static const bool False = false;\n";
    out << "static const Value None = Value();\n\n";

    if (needsPyToString) {
        out << "template <typename T>\n";
        out << "static " << stringType << " py_to_string(const T& x) {\n";
        out << "    " << ostringstreamType << " ss; ss << x; return ss.str();\n";
        out << "}\n\n";
        out << "static inline " << stringType << " py_to_string(bool b) { return b ? " << trueLiteral << " : " << falseLiteral << "; }\n";
        out << "static inline " << stringType << " py_to_string(const " << stringType << "& s) { return s; }\n";
        out << "static inline " << stringType << " py_to_string(const Value& x) { return to_string_value(x); }\n";
        out << "static inline " << stringType << " py_to_string(const List& list) { return to_string_value(Value(list)); }\n\n";
        out << "template <typename T>\n";
        out << "static " << stringType << " py_to_string(const std::vector<T>& v) {\n";
        out << "    " << ostringstreamType << " ss; ss << " << listOpenLiteral << ";\n";
        out << "    for (std::size_t i = 0; i < v.size(); ++i) {\n";
        out << "        if (i) ss << " << listSepLiteral << ";\n";
        out << "        ss << py_to_string(v[i]);\n";
        out << "    }\n";
        out << "    ss << " << listCloseLiteral << ";\n";
        out << "    return ss.str();\n";
        out << "}\n\n";
    }

    if (needsSplit) {
        out << "static std::vector<" << stringType << "> py_split(const " << stringType << "& s) {\n";
        out << "    std::vector<" << stringType << "> out;\n";
        out << "    " << ostringstreamType << " token;\n";
        out << "    std::basic_istringstream<" << (useWideStrings ? "wchar_t" : "char") << "> iss(s);\n";
        out << "    " << stringType << " word;\n";
        out << "    while (iss >> word) { out.push_back(word); }\n";
        out << "    return out;\n";
        out << "}\n\n";
        out << "static std::vector<" << stringType << "> py_split(const " << stringType << "& s, const " << stringType
            << "& delim) {\n";
        out << "    if (delim.empty()) return py_split(s);\n";
        out << "    std::vector<" << stringType << "> out;\n";
        out << "    std::size_t pos = 0;\n";
        out << "    while (true) {\n";
        out << "        const std::size_t next = s.find(delim, pos);\n";
        out << "        if (next == " << stringType << "::npos) {\n";
        out << "            out.push_back(s.substr(pos));\n";
        out << "            break;\n";
        out << "        }\n";
        out << "        out.push_back(s.substr(pos, next - pos));\n";
        out << "        pos = next + delim.size();\n";
        out << "    }\n";
        out << "    return out;\n";
        out << "}\n\n";
    }

    if (needsLen) {
        out << "template <typename T>\n";
        out << "static inline int py_len(const std::vector<T>& v) { return static_cast<int>(v.size()); }\n";
        out << "static inline int py_len(const " << stringType << "& s) { return static_cast<int>(s.size()); }\n\n";
    }

    if (needsInput) {
        out << "static " << stringType << " py_input(const " << stringType << "& prompt = " << (useWideStrings ? "L\"\"" : "\"\"")
            << ") {\n";
        out << "    if (!prompt.empty()) { " << coutName << " << prompt; " << coutName << ".flush(); }\n";
        out << "    " << stringType << " line;\n";
        out << "    std::getline(" << cinName << ", line);\n";
        out << "    return line;\n";
        out << "}\n\n";
    }

    if (needsFloat) {
        out << "static inline double py_float(const " << stringType << "& s) { return std::stod(s); }\n";
        out << "static inline double py_float(" << charPtrType << " s) { return std::stod(s); }\n";
        out << "static inline double py_float(double v) { return v; }\n";
        out << "static inline double py_float(int v) { return static_cast<double>(v); }\n\n";
    }

    if (needsInt) {
        out << "static inline long long py_int(const " << stringType << "& s) { return std::stoll(s); }\n";
        out << "static inline long long py_int(" << charPtrType << " s) { return std::stoll(s); }\n";
        out << "static inline long long py_int(double v) { return static_cast<long long>(v); }\n";
        out << "static inline long long py_int(int v) { return v; }\n\n";
    }

    if (needsListHelper) {
        out << "static inline List& py_list(Value& v) {\n";
        out << "    if (!std::holds_alternative<List>(v.v)) { v.v = List{}; }\n";
        out << "    return std::get<List>(v.v);\n";
        out << "}\n";
        out << "static inline const List& py_list(const Value& v) {\n";
        out << "    return std::get<List>(v.v);\n";
        out << "}\n\n";
    }

    std::function<bool(const std::vector<Node> &)> hasReturnValue = [&](const std::vector<Node> &block) -> bool {
        for (const auto &n : block) {
            if (n.type == Node::Type::Function) {
                continue;
            }
            if (n.type == Node::Type::Return && !trim(n.expression).empty()) {
                return true;
            }
            if (hasReturnValue(n.body) || hasReturnValue(n.elifs) || hasReturnValue(n.elseBody)) {
                return true;
            }
        }
        return false;
    };

    auto toCppExpr = [&](const std::string &expr) {
        const std::string t = translatePythonExprToCpp(expr);
        if (!useWideStrings) {
            return t;
        }
        std::string widened = widenCppStringLiterals(t);
        widened = widenCppCharLiterals(widened);
        widened = replaceAll(widened, "std::string(", "std::wstring(");
        return replaceAll(widened, "std::string::npos", "std::wstring::npos");
    };
    auto toCppCondition = [&](const std::string &expr, bool useValueList) {
        const std::string t = translatePythonConditionToCpp(expr, listVars, charVars, useValueList);
        if (!useWideStrings) {
            return t;
        }
        std::string widened = widenCppStringLiterals(t);
        widened = widenCppCharLiterals(widened);
        widened = replaceAll(widened, "std::string(", "std::wstring(");
        return replaceAll(widened, "std::string::npos", "std::wstring::npos");
    };
    auto isIdentifier = [](const std::string &t) {
        return std::regex_match(t, std::regex(R"([A-Za-z_]\w*)"));
    };
    auto isStringLiteral = [](const std::string &t) {
        return t.size() >= 2 && ((t.front() == '"' && t.back() == '"') || (t.front() == '\'' && t.back() == '\''));
    };
    auto isIntLiteral = [](const std::string &t) { return std::regex_match(t, std::regex(R"(-?\d+)")); };
    std::function<std::string(const std::string &)> asValueExpr = [&](const std::string &expr) {
        const std::string t = trim(toCppExpr(expr));
        if (t.empty()) {
            return std::string("Value()");
        }
        if (isStringLiteral(t) || isIntLiteral(t) || std::regex_match(t, std::regex(R"(-?\d+(?:\.\d+)?)"))) {
            return std::string("Value(") + t + ")";
        }
        if (t == "True" || t == "False") {
            return std::string("Value(") + t + ")";
        }
        if (t == "None") {
            return std::string("None");
        }
        return t;
    };

    auto listExprFromPython = [&](const std::string &init) {
        std::string contents = trim(init);
        if (!contents.empty() && contents.front() == '[' && contents.back() == ']') {
            contents = contents.substr(1, contents.size() - 2);
        }
        const auto items = splitTopLevelArgs(contents);
        std::string expr = "List{";
        for (std::size_t i = 0; i < items.size(); ++i) {
            if (i > 0) {
                expr += ", ";
            }
            const std::string item = trim(items[i]);
            if (item.empty()) {
                expr += "Value()";
            } else if (isIdentifier(item)) {
                expr += item;
            } else {
                expr += asValueExpr(item);
            }
        }
        expr += "}";
        return expr;
    };

    std::function<void(const std::vector<Node> &, int, bool, bool)> emitBlock =
        [&](const std::vector<Node> &block, int indent, bool inValueFunction, bool inMain) {
            for (const auto &node : block) {
                switch (node.type) {
                case Node::Type::Function: {
                    const bool returnsValue = hasReturnValue(node.body);
                    std::string signature = (returnsValue ? "Value" : "void");
                    signature += " " + node.name + "(";
                    for (std::size_t i = 0; i < node.params.size(); ++i) {
                        if (i > 0) {
                            signature += ", ";
                        }
                        const std::string paramName = sanitizePythonIdentifier(node.params[i]);
                        signature += "Value " + (paramName.empty() ? ("arg" + std::to_string(i)) : paramName);
                    }
                    signature += ")";
                    const std::string prefix = node.cppSpecifiers.empty() ? "" : (node.cppSpecifiers + " ");
                    emitIndented(out, indent, prefix + signature + " {");

                    std::unordered_set<std::string> assigned;
                    std::function<void(const std::vector<Node> &)> collectAssigned = [&](const std::vector<Node> &b) {
                        for (const auto &n : b) {
                            if (n.type == Node::Type::Function) {
                                continue;
                            }
                            if (n.type == Node::Type::VarDecl && !n.varName.empty()) {
                                assigned.insert(n.varName);
                            }
                            collectAssigned(n.body);
                            for (const auto &e : n.elifs) {
                                collectAssigned(e.body);
                            }
                            collectAssigned(n.elseBody);
                        }
                    };
                    collectAssigned(node.body);
                    for (const auto &p : node.params) {
                        const std::string paramName = sanitizePythonIdentifier(p);
                        if (!paramName.empty()) {
                            assigned.erase(paramName);
                        }
                    }
                    for (const auto &name : assigned) {
                        emitIndented(out, indent + 4, "Value " + name + ";");
                    }

                    emitBlock(node.body, indent + 4, returnsValue, false);
                    if (returnsValue && !allPathsReturnValue(node.body)) {
                        emitIndented(out, indent + 4, "return Value();");
                    }
                    emitIndented(out, indent, "}\n");
                    break;
                }
                case Node::Type::If:
                    emitIndented(out, indent, "if (" + toCppCondition(node.expression, needsListHelper) + ") {");
                    emitBlock(node.body, indent + 4, inValueFunction, inMain);
                    for (const auto &elifNode : node.elifs) {
                        emitIndented(out, indent, "} else if (" + toCppCondition(elifNode.expression, needsListHelper) + ") {");
                        emitBlock(elifNode.body, indent + 4, inValueFunction, inMain);
                    }
                    if (!node.elseBody.empty()) {
                        emitIndented(out, indent, "} else {");
                        emitBlock(node.elseBody, indent + 4, inValueFunction, inMain);
                    }
                    emitIndented(out, indent, "}");
                    break;
                case Node::Type::For: {
                    std::string header;
                    if (node.forStyle == Node::ForStyle::Range) {
                        const auto argCount = node.rangeArgs.size();
                        const std::string &var = node.name.empty() ? std::string("i") : node.name;
                        if (argCount == 1) {
                            header = "for (int " + var + " = 0; " + var + " < " + toCppExpr(node.rangeArgs[0]) + "; ++" + var + ")";
                        } else if (argCount == 2) {
                            header = "for (int " + var + " = " + toCppExpr(node.rangeArgs[0]) + "; " + var + " < " +
                                     toCppExpr(node.rangeArgs[1]) + "; ++" + var + ")";
                        } else if (argCount == 3) {
                            header = "for (int " + var + " = " + toCppExpr(node.rangeArgs[0]) + "; " + var + " < " +
                                     toCppExpr(node.rangeArgs[1]) + "; " + var + " += " + toCppExpr(node.rangeArgs[2]) + ")";
                        }
                    } else if (node.forStyle == Node::ForStyle::Iterable) {
                        const std::string var = node.name.empty() ? "item" : node.name;
                        header = "for (auto " + var + " : " + toCppExpr(node.expression) + ")";
                    } else {
                        header = "for (" + toCppExpr(node.init) + "; " + toCppExpr(node.condition) + "; " + toCppExpr(node.increment) +
                                 ")";
                    }
                    emitIndented(out, indent, header + " {");
                    emitBlock(node.body, indent + 4, inValueFunction, inMain);
                    emitIndented(out, indent, "}");
                    break;
                }
                case Node::Type::While:
                    emitIndented(out, indent, "while (" + toCppCondition(node.expression, needsListHelper) + ") {");
                    emitBlock(node.body, indent + 4, inValueFunction, inMain);
                    emitIndented(out, indent, "}");
                    break;
                case Node::Type::Print:
                    if (!node.expression.empty()) {
                        const auto args = splitTopLevelArgs(node.expression);
                        if (args.size() > 1) {
                            std::string chain = coutName;
                            for (std::size_t i = 0; i < args.size(); ++i) {
                                if (i > 0) {
                                    chain += " << " + spaceLiteral;
                                }
                                chain += " << " + asValueExpr(args[i]);
                            }
                            chain += " << std::endl;";
                            emitIndented(out, indent, chain);
                        } else {
                            emitIndented(out, indent, coutName + " << " + asValueExpr(node.expression) + " << std::endl;");
                        }
                    } else {
                        emitIndented(out, indent, coutName + " << std::endl;");
                    }
                    break;
                case Node::Type::Return:
                    if (inMain) {
                        emitIndented(out, indent, "return 0;");
                        break;
                    }
                    if (node.expression.empty()) {
                        emitIndented(out, indent, inValueFunction ? "return Value();" : "return;");
                    } else {
                        emitIndented(out, indent, "return " + asValueExpr(node.expression) + ";");
                    }
                    break;
                case Node::Type::VarDecl: {
                    if (node.isArray) {
                        emitIndented(out, indent, node.varName + " = " + listExprFromPython(node.initializer) + ";");
                    } else {
                        emitIndented(out, indent, node.varName + " = " + asValueExpr(node.initializer) + ";");
                    }
                    break;
                }
                case Node::Type::Expr:
                    if (node.expression.empty()) {
                        emitIndented(out, indent, ";");
                        break;
                    }
                    {
                        std::string listName;
                        std::string argExpr;
                        if (parsePythonListAppend(node.expression, listName, argExpr)) {
                            emitIndented(out, indent, "py_list(" + listName + ").push_back(" + asValueExpr(argExpr) + ");");
                            break;
                        }
                        if (parsePythonListClear(node.expression, listName)) {
                            emitIndented(out, indent, "py_list(" + listName + ").clear();");
                            break;
                        }
                        const std::string expr = toCppExpr(node.expression);
                        if (!expr.empty() && (expr.back() == ';' || expr.back() == '}')) {
                            emitIndented(out, indent, expr);
                    } else {
                            emitIndented(out, indent, expr + ';');
                        }
                    }
                    break;
                case Node::Type::Break:
                    emitIndented(out, indent, "break;");
                    break;
                case Node::Type::Continue:
                    emitIndented(out, indent, "continue;");
                    break;
                case Node::Type::Pass:
                    emitIndented(out, indent, ";");
                    break;
                }
            }
        };

    std::vector<Node> functions;
    std::vector<Node> mainNodes;
    for (const auto &n : nodes) {
        if (n.type == Node::Type::Function) {
            functions.push_back(n);
        } else {
            mainNodes.push_back(n);
        }
    }

    if (!functions.empty()) {
        emitBlock(functions, 0, false, false);
        out << "\n";
    }

    out << "int main() {\n";
    if (useWideStrings) {
        emitIndented(out, 4, "_setmode(_fileno(stdout), _O_U16TEXT);");
        emitIndented(out, 4, "_setmode(_fileno(stdin), _O_U16TEXT);");
    }
    if (useWideStrings) {
        emitIndented(out, 4, "_setmode(_fileno(stdout), _O_U16TEXT);");
        emitIndented(out, 4, "_setmode(_fileno(stdin), _O_U16TEXT);");
    }
    if (useWideStrings) {
        emitIndented(out, 4, "_setmode(_fileno(stdout), _O_U16TEXT);");
        emitIndented(out, 4, "_setmode(_fileno(stdin), _O_U16TEXT);");
    }
    if (useWideStrings) {
        emitIndented(out, 4, "_setmode(_fileno(stdout), _O_U16TEXT);");
        emitIndented(out, 4, "_setmode(_fileno(stdin), _O_U16TEXT);");
    }

    std::unordered_set<std::string> mainAssigned;
    std::function<void(const std::vector<Node> &)> collectMainAssigned = [&](const std::vector<Node> &b) {
        for (const auto &n : b) {
            if (n.type == Node::Type::Function) {
                continue;
            }
            if (n.type == Node::Type::VarDecl && !n.varName.empty()) {
                mainAssigned.insert(n.varName);
            }
            collectMainAssigned(n.body);
            for (const auto &e : n.elifs) {
                collectMainAssigned(e.body);
            }
            collectMainAssigned(n.elseBody);
        }
    };
    collectMainAssigned(mainNodes);
    for (const auto &name : mainAssigned) {
        emitIndented(out, 4, "Value " + name + ";");
    }

    emitBlock(mainNodes, 4, false, true);
    if (!hasReturnValue(mainNodes)) {
        emitIndented(out, 4, "return 0;");
    }
    out << "}\n";
    return out.str();
}

namespace {

std::string generateCppStatic(const std::vector<Node> &nodes,
                              const std::unordered_map<std::string, StaticFunctionInfo> &staticFns) {
    std::ostringstream out;

    std::function<bool(const std::vector<Node> &)> hasPrint = [&](const std::vector<Node> &block) -> bool {
        for (const auto &n : block) {
            if (n.type == Node::Type::Print) {
                return true;
            }
            if (hasPrint(n.body)) {
                return true;
            }
            for (const auto &e : n.elifs) {
                if (hasPrint(e.body)) {
                    return true;
                }
            }
            if (hasPrint(n.elseBody)) {
                return true;
            }
        }
        return false;
    };

    const bool needsPyToString =
        hasPrint(nodes) || hasPythonFStringUsage(nodes) || hasPythonCallUsage(nodes, "str");
    const bool needsInput = hasPythonCallUsage(nodes, "input");
    const bool needsFloat = hasPythonCallUsage(nodes, "float");
    const bool needsInt = hasPythonCallUsage(nodes, "int");
    const bool needsBoolConstants = hasPythonBoolLiteralUsage(nodes);
    const bool needsSplit = hasPythonSplitUsage(nodes);
    const bool needsLen = hasPythonLenUsage(nodes);
    const auto listVars = collectListVars(nodes);
    const auto charVars = collectCharIterVars(nodes, listVars);
    const bool useWideStrings = hasNonAsciiStringLiteralUsage(nodes);

    const std::string stringType = useWideStrings ? "std::wstring" : "std::string";
    const std::string charPtrType = useWideStrings ? "const wchar_t*" : "const char*";
    const std::string ostringstreamType = useWideStrings ? "std::wostringstream" : "std::ostringstream";
    const std::string ostreamType = useWideStrings ? "std::wostream" : "std::ostream";
    const std::string coutName = useWideStrings ? "std::wcout" : "std::cout";
    const std::string cinName = useWideStrings ? "std::wcin" : "std::cin";
    const std::string toStringFn = useWideStrings ? "std::to_wstring" : "std::to_string";
    const std::string noneLiteral = useWideStrings ? "L\"None\"" : "\"None\"";
    const std::string trueLiteral = useWideStrings ? "L\"True\"" : "\"True\"";
    const std::string falseLiteral = useWideStrings ? "L\"False\"" : "\"False\"";
    const std::string listOpenLiteral = useWideStrings ? "L\"[\"" : "\"[\"";
    const std::string listSepLiteral = useWideStrings ? "L\", \"" : "\", \"";
    const std::string listCloseLiteral = useWideStrings ? "L\"]\"" : "\"]\"";
    const std::string spaceLiteral = useWideStrings ? "L\" \"" : "\" \"";

    std::function<bool(const std::vector<Node> &)> usesValueRuntime = [&](const std::vector<Node> &block) -> bool {
        for (const auto &n : block) {
            if (n.type == Node::Type::VarDecl && n.isArray) {
                std::string contents = trim(n.initializer);
                if (!contents.empty() && contents.front() == '[' && contents.back() == ']') {
                    contents = contents.substr(1, contents.size() - 2);
                }
                if (!contents.empty() && contents.front() == '{' && contents.back() == '}') {
                    contents = contents.substr(1, contents.size() - 2);
                }
                contents = trim(contents);
                const auto parts = splitTopLevelArgs(contents);
                bool anyInt = false;
                bool anyDouble = false;
                bool anyString = false;
                bool anyBool = false;
                bool anyOther = false;
                for (const auto &p : parts) {
                    const auto k = classifyPythonExprKind(p);
                    if (k == InitKind::Int) {
                        anyInt = true;
                    } else if (k == InitKind::Double) {
                        anyDouble = true;
                    } else if (k == InitKind::String) {
                        anyString = true;
                    } else if (k == InitKind::Bool) {
                        anyBool = true;
                    } else {
                        anyOther = true;
                    }
                }
                const bool mixed = (anyOther || (anyString && (anyInt || anyDouble || anyBool)) ||
                                    (anyBool && (anyInt || anyDouble || anyString)));
                if (mixed) {
                    return true;
                }
            }
            if (usesValueRuntime(n.body)) {
                return true;
            }
            for (const auto &e : n.elifs) {
                if (usesValueRuntime(e.body)) {
                    return true;
                }
            }
            if (usesValueRuntime(n.elseBody)) {
                return true;
            }
        }
        return false;
    };

    const bool needsValue = usesValueRuntime(nodes);

    out << "#include <iostream>\n";
    if (needsPyToString || needsValue) {
        out << "#include <sstream>\n";
    }
    out << "#include <string>\n";
    out << "#include <vector>\n\n";
    if (needsSplit) {
        out << "#include <sstream>\n";
    }
    if (useWideStrings) {
        out << "#include <io.h>\n";
        out << "#include <fcntl.h>\n\n";
    }

    if (needsValue) {
        out << "#include <cstdint>\n";
        out << "#include <stdexcept>\n";
        out << "#include <variant>\n\n";

        out << "struct Value {\n";
        out << "    using List = std::vector<Value>;\n";
        out << "    using Storage = std::variant<std::monostate, bool, std::int64_t, double, " << stringType << ", List>;\n";
        out << "    Storage v;\n";
        out << "    Value() : v(std::monostate{}) {}\n";
        out << "    Value(bool b) : v(b) {}\n";
        out << "    Value(int i) : v(static_cast<std::int64_t>(i)) {}\n";
        out << "    Value(std::int64_t i) : v(i) {}\n";
        out << "    Value(double d) : v(d) {}\n";
        out << "    Value(" << charPtrType << " s) : v(" << stringType << "(s)) {}\n";
        out << "    Value(" << stringType << " s) : v(std::move(s)) {}\n";
        out << "    Value(List list) : v(std::move(list)) {}\n";
        out << "};\n\n";
        out << "using List = Value::List;\n\n";

        out << "static inline " << stringType << " to_string_value(const Value& x) {\n";
        out << "    struct Visitor {\n";
        out << "        " << stringType << " operator()(std::monostate) const { return " << noneLiteral << "; }\n";
        out << "        " << stringType << " operator()(bool b) const { return b ? " << trueLiteral << " : " << falseLiteral << "; }\n";
        out << "        " << stringType << " operator()(std::int64_t i) const { return " << toStringFn << "(i); }\n";
        out << "        " << stringType << " operator()(double d) const { " << ostringstreamType << " ss; ss << d; return ss.str(); }\n";
        out << "        " << stringType << " operator()(const " << stringType << "& s) const { return s; }\n";
        out << "        " << stringType << " operator()(const List& list) const {\n";
        out << "            " << ostringstreamType << " ss; ss << " << listOpenLiteral << ";\n";
        out << "            for (std::size_t i = 0; i < list.size(); ++i) {\n";
        out << "                if (i) ss << " << listSepLiteral << ";\n";
        out << "                ss << to_string_value(list[i]);\n";
        out << "            }\n";
        out << "            ss << " << listCloseLiteral << ";\n";
        out << "            return ss.str();\n";
        out << "        }\n";
        out << "    };\n";
        out << "    return std::visit(Visitor{}, x.v);\n";
        out << "}\n\n";

        out << "static inline bool is_number(const Value& x) {\n";
        out << "    return std::holds_alternative<std::int64_t>(x.v) || std::holds_alternative<double>(x.v);\n";
        out << "}\n\n";

        out << "static inline double as_double(const Value& x) {\n";
        out << "    if (std::holds_alternative<double>(x.v)) return std::get<double>(x.v);\n";
        out << "    if (std::holds_alternative<std::int64_t>(x.v)) return static_cast<double>(std::get<std::int64_t>(x.v));\n";
        out << "    throw std::runtime_error(\"Value is not numeric\");\n";
        out << "}\n\n";

        out << "static inline Value operator+(const Value& a, const Value& b) {\n";
        out << "    if (is_number(a) && is_number(b)) {\n";
        out << "        if (std::holds_alternative<double>(a.v) || std::holds_alternative<double>(b.v)) {\n";
        out << "            return Value(as_double(a) + as_double(b));\n";
        out << "        }\n";
        out << "        return Value(std::get<std::int64_t>(a.v) + std::get<std::int64_t>(b.v));\n";
        out << "    }\n";
        out << "    if (std::holds_alternative<" << stringType << ">(a.v) || std::holds_alternative<" << stringType << ">(b.v)) {\n";
        out << "        return Value(to_string_value(a) + to_string_value(b));\n";
        out << "    }\n";
        out << "    throw std::runtime_error(\"Unsupported types for +\");\n";
        out << "}\n\n";

        out << "static inline bool operator==(const Value& a, const Value& b) {\n";
        out << "    if (is_number(a) && is_number(b)) return as_double(a) == as_double(b);\n";
        out << "    if (std::holds_alternative<bool>(a.v) && std::holds_alternative<bool>(b.v)) return std::get<bool>(a.v) == std::get<bool>(b.v);\n";
        out << "    if (std::holds_alternative<" << stringType << ">(a.v) && std::holds_alternative<" << stringType
            << ">(b.v)) return std::get<" << stringType << ">(a.v) == std::get<" << stringType << ">(b.v);\n";
        out << "    if (std::holds_alternative<List>(a.v) && std::holds_alternative<List>(b.v)) return to_string_value(a) == to_string_value(b);\n";
        out << "    if (std::holds_alternative<std::monostate>(a.v) && std::holds_alternative<std::monostate>(b.v)) return true;\n";
        out << "    return false;\n";
        out << "}\n\n";

        out << "static inline " << ostreamType << "& operator<<(" << ostreamType << "& os, const Value& x) {\n";
        out << "    os << to_string_value(x);\n";
        out << "    return os;\n";
        out << "}\n\n";

        out << "static const bool True = true;\n";
        out << "static const bool False = false;\n";
        out << "static const Value None = Value();\n\n";
    }

    if (needsPyToString) {
        out << "template <typename T>\n";
        out << "static " << stringType << " py_to_string(const T& x) {\n";
        out << "    " << ostringstreamType << " ss; ss << x; return ss.str();\n";
        out << "}\n\n";
        out << "static inline " << stringType << " py_to_string(bool b) { return b ? " << trueLiteral << " : " << falseLiteral << "; }\n";
        out << "static inline " << stringType << " py_to_string(const " << stringType << "& s) { return s; }\n\n";
        if (needsValue) {
            out << "static inline " << stringType << " py_to_string(const Value& x) { return to_string_value(x); }\n";
            out << "static inline " << stringType << " py_to_string(const List& list) { return to_string_value(Value(list)); }\n\n";
        }
        out << "template <typename T>\n";
        out << "static " << stringType << " py_to_string(const std::vector<T>& v) {\n";
        out << "    " << ostringstreamType << " ss; ss << " << listOpenLiteral << ";\n";
        out << "    for (std::size_t i = 0; i < v.size(); ++i) {\n";
        out << "        if (i) ss << " << listSepLiteral << ";\n";
        out << "        ss << py_to_string(v[i]);\n";
        out << "    }\n";
        out << "    ss << " << listCloseLiteral << ";\n";
        out << "    return ss.str();\n";
        out << "}\n\n";
    }

    if (needsInput) {
        out << "static " << stringType << " py_input(const " << stringType << "& prompt = " << (useWideStrings ? "L\"\"" : "\"\"")
            << ") {\n";
        out << "    if (!prompt.empty()) { " << coutName << " << prompt; " << coutName << ".flush(); }\n";
        out << "    " << stringType << " line;\n";
        out << "    std::getline(" << cinName << ", line);\n";
        out << "    return line;\n";
        out << "}\n\n";
    }

    if (needsSplit) {
        out << "static std::vector<" << stringType << "> py_split(const " << stringType << "& s) {\n";
        out << "    std::vector<" << stringType << "> out;\n";
        out << "    std::basic_istringstream<" << (useWideStrings ? "wchar_t" : "char") << "> iss(s);\n";
        out << "    " << stringType << " word;\n";
        out << "    while (iss >> word) { out.push_back(word); }\n";
        out << "    return out;\n";
        out << "}\n\n";
        out << "static std::vector<" << stringType << "> py_split(const " << stringType << "& s, const " << stringType
            << "& delim) {\n";
        out << "    if (delim.empty()) return py_split(s);\n";
        out << "    std::vector<" << stringType << "> out;\n";
        out << "    std::size_t pos = 0;\n";
        out << "    while (true) {\n";
        out << "        const std::size_t next = s.find(delim, pos);\n";
        out << "        if (next == " << stringType << "::npos) {\n";
        out << "            out.push_back(s.substr(pos));\n";
        out << "            break;\n";
        out << "        }\n";
        out << "        out.push_back(s.substr(pos, next - pos));\n";
        out << "        pos = next + delim.size();\n";
        out << "    }\n";
        out << "    return out;\n";
        out << "}\n\n";
    }

    if (needsLen) {
        out << "template <typename T>\n";
        out << "static inline int py_len(const std::vector<T>& v) { return static_cast<int>(v.size()); }\n";
        out << "static inline int py_len(const " << stringType << "& s) { return static_cast<int>(s.size()); }\n\n";
    }

    if (needsFloat) {
        out << "static inline double py_float(const " << stringType << "& s) { return std::stod(s); }\n";
        out << "static inline double py_float(" << charPtrType << " s) { return std::stod(s); }\n";
        out << "static inline double py_float(double v) { return v; }\n";
        out << "static inline double py_float(int v) { return static_cast<double>(v); }\n\n";
    }

    if (needsInt) {
        out << "static inline long long py_int(const " << stringType << "& s) { return std::stoll(s); }\n";
        out << "static inline long long py_int(" << charPtrType << " s) { return std::stoll(s); }\n";
        out << "static inline long long py_int(double v) { return static_cast<long long>(v); }\n";
        out << "static inline long long py_int(int v) { return v; }\n\n";
    }

    if (needsBoolConstants && !needsValue) {
        out << "static const bool True = true;\n";
        out << "static const bool False = false;\n\n";
    }

    std::function<bool(const std::vector<Node> &)> hasReturnValue = [&](const std::vector<Node> &block) -> bool {
        for (const auto &n : block) {
            if (n.type == Node::Type::Function) {
                continue;
            }
            if (n.type == Node::Type::Return && !trim(n.expression).empty()) {
                return true;
            }
            if (hasReturnValue(n.body) || hasReturnValue(n.elifs) || hasReturnValue(n.elseBody)) {
                return true;
            }
        }
        return false;
    };

    auto toCppExpr = [&](const std::string &expr) {
        const std::string t = translatePythonExprToCpp(expr);
        if (!useWideStrings) {
            return t;
        }
        std::string widened = widenCppStringLiterals(t);
        widened = widenCppCharLiterals(widened);
        widened = replaceAll(widened, "std::string(", "std::wstring(");
        return replaceAll(widened, "std::string::npos", "std::wstring::npos");
    };
    auto toCppCondition = [&](const std::string &expr) {
        const std::string t = translatePythonConditionToCpp(expr, listVars, charVars, false);
        if (!useWideStrings) {
            return t;
        }
        std::string widened = widenCppStringLiterals(t);
        widened = widenCppCharLiterals(widened);
        widened = replaceAll(widened, "std::string(", "std::wstring(");
        return replaceAll(widened, "std::string::npos", "std::wstring::npos");
    };
    auto mapType = [&](const std::string &type) {
        return useWideStrings ? replaceAll(type, "std::string", "std::wstring") : type;
    };

    auto listInitForCpp = [&](const std::string &init) {
        std::string contents = trim(init);
        if (!contents.empty() && contents.front() == '[' && contents.back() == ']') {
            contents = contents.substr(1, contents.size() - 2);
        }
        if (!contents.empty() && contents.front() == '{' && contents.back() == '}') {
            contents = contents.substr(1, contents.size() - 2);
        }
        return trim(contents);
    };

    auto inferElementType = [&](const std::string &items) {
        const auto parts = splitTopLevelArgs(items);
        bool anyInt = false;
        bool anyDouble = false;
        bool anyString = false;
        bool anyBool = false;
        bool anyOther = false;
        for (const auto &p : parts) {
            const auto k = classifyPythonExprKind(p);
            if (k == InitKind::Int) {
                anyInt = true;
            } else if (k == InitKind::Double) {
                anyDouble = true;
            } else if (k == InitKind::String) {
                anyString = true;
            } else if (k == InitKind::Bool) {
                anyBool = true;
            } else {
                anyOther = true;
            }
        }
        if (anyOther) {
            return std::string{};
        }
        if (anyString && (anyInt || anyDouble || anyBool)) {
            return std::string{};
        }
        if (anyBool && (anyInt || anyDouble || anyString)) {
            return std::string{};
        }
        if (anyString) {
            return std::string("std::string");
        }
        if (anyBool) {
            return std::string("bool");
        }
        if (anyDouble) {
            return std::string("double");
        }
        if (anyInt) {
            return std::string("int");
        }
        return std::string("int");
    };

    std::function<std::string(const std::string &)> listExprAsListValue = [&](const std::string &init) -> std::string {
        std::string contents = trim(init);
        if (!contents.empty() && contents.front() == '[' && contents.back() == ']') {
            contents = contents.substr(1, contents.size() - 2);
        }
        const auto items = splitTopLevelArgs(contents);
        std::string expr = "List{";
        for (std::size_t i = 0; i < items.size(); ++i) {
            if (i) {
                expr += ", ";
            }
            const std::string t = trim(items[i]);
            if (t.empty()) {
                expr += "Value()";
                continue;
            }
            if (t == "None") {
                expr += "None";
                continue;
            }
            if (!t.empty() && t.front() == '[' && t.back() == ']') {
                expr += "Value(" + listExprAsListValue(t) + ")";
                continue;
            }
            expr += "Value(" + toCppExpr(t) + ")";
        }
        expr += "}";
        return expr;
    };

    auto inferScalarType = [&](const std::string &init) -> std::string {
        static const std::unordered_map<std::string, std::string> emptyTypes;
        return inferScalarTypeWithContext(init, emptyTypes);
    };

    struct HoistedVarInfo {
        std::string type;
        bool mustHoist = false; // true => первое присваивание внутри вложенного блока
    };

    auto inferHoistedVars = [&](const std::vector<Node> &scope) {
        std::unordered_map<std::string, std::string> types;
        std::unordered_map<std::string, bool> firstIsTopLevel;

        auto inferScalarWithContext = [&](const std::string &init) { return inferScalarTypeWithContext(init, types); };

        auto unifyScalar = [&](std::string current, const std::string &next) {
            if (current.empty() || current == "auto") {
                return next;
            }
            if (next.empty() || next == "auto") {
                return current;
            }
            if ((current == "int" && next == "double") || (current == "double" && next == "int")) {
                return std::string("double");
            }
            if (current == next) {
                return current;
            }
            return std::string("auto");
        };

        auto unifyVector = [&](std::string current, const std::string &next) {
            if (current.empty() || current == "auto") {
                return next;
            }
            if (next.empty() || next == "auto") {
                return current;
            }
            if (current == next) {
                return current;
            }
            // расширение чисел для векторов
            if ((current == "std::vector<int>" && next == "std::vector<double>") ||
                (current == "std::vector<double>" && next == "std::vector<int>")) {
                return std::string("std::vector<double>");
            }
            return std::string("auto");
        };

        std::function<void(const std::vector<Node> &, bool)> walk = [&](const std::vector<Node> &b, bool isTopLevel) {
            for (const auto &n : b) {
                if (n.type == Node::Type::Function) {
                    continue;
                }
                if (n.type == Node::Type::VarDecl) {
                    if (firstIsTopLevel.find(n.varName) == firstIsTopLevel.end()) {
                        firstIsTopLevel[n.varName] = isTopLevel;
                    }
                    if (n.isArray) {
                        const std::string contents = listInitForCpp(n.initializer);
                        if (!contents.empty()) {
                            const std::string elem = inferElementType(contents);
                            if (elem.empty()) {
                                const auto it = types.find(n.varName);
                                if (it == types.end() || it->second.empty() || it->second == "List") {
                                    types[n.varName] = "List";
                                } else {
                                    types[n.varName] = "auto";
                                }
                            } else {
                                const std::string next = "std::vector<" + elem + ">";
                                types[n.varName] = unifyVector(types[n.varName], next);
                            }
                        } else if (types.find(n.varName) == types.end()) {
                            types.emplace(n.varName, std::string{});
                        }
                    } else {
                        const std::string next = inferScalarWithContext(n.initializer);
                        types[n.varName] = unifyScalar(types[n.varName], next);
                    }
                }
                if (n.type == Node::Type::Expr) {
                    std::string listName;
                    std::string argExpr;
                    if (parsePythonListAppend(n.expression, listName, argExpr)) {
                        const std::string elemType = inferScalarWithContext(argExpr);
                        if (!elemType.empty() && elemType != "auto") {
                            const std::string next = "std::vector<" + elemType + ">";
                            types[listName] = unifyVector(types[listName], next);
                        }
                    }
                    std::smatch assignMatch;
                    const std::string expr = trim(n.expression);
                    if (std::regex_match(expr, assignMatch, std::regex(R"((\w+)\s*(\+=|-=|\*=|/=)\s*(.+))"))) {
                        const std::string lhs = std::string(assignMatch[1]);
                        const std::string op = std::string(assignMatch[2]);
                        const std::string rhs = trim(std::string(assignMatch[3]));
                        std::string rhsType = inferScalarWithContext(rhs);
                        if (op == "/=") {
                            rhsType = "double";
                        }
                        if (!rhsType.empty()) {
                            types[lhs] = unifyScalar(types[lhs], rhsType);
                        }
                    }
                }
                walk(n.body, false);
                for (const auto &e : n.elifs) {
                    walk(e.body, false);
                }
                walk(n.elseBody, false);
            }
        };
        walk(scope, true);

        std::unordered_map<std::string, HoistedVarInfo> result;
        result.reserve(types.size());
        for (const auto &kv : types) {
            HoistedVarInfo info;
            info.type = kv.second;
            const auto it = firstIsTopLevel.find(kv.first);
            info.mustHoist = (it != firstIsTopLevel.end() && it->second == false);
            result.emplace(kv.first, std::move(info));
        }
        return result;
    };

    std::function<void(const std::vector<Node> &, int, std::unordered_set<std::string>, const std::unordered_map<std::string, HoistedVarInfo> &)>
        emitBlock = [&](const std::vector<Node> &block, int indent, std::unordered_set<std::string> declared,
                        const std::unordered_map<std::string, HoistedVarInfo> &hoistedVars) {
            for (const auto &node : block) {
                switch (node.type) {
                case Node::Type::Function: {
                    const auto fnIt = staticFns.find(node.name);
                    const bool hasParams = !node.params.empty();
                    const bool typedParams = (fnIt != staticFns.end() && fnIt->second.paramTypes.size() == node.params.size() &&
                                              !fnIt->second.paramTypes.empty());
                    const bool templateParams = (hasParams && !typedParams);
                    std::string signature;
                    const bool returnsValue = hasReturnValue(node.body);
                    if (!node.returnType.empty() && (returnsValue || node.returnType == "void")) {
                        signature = node.returnType;
                    } else if (fnIt != staticFns.end() && !fnIt->second.returnType.empty() &&
                               (returnsValue || fnIt->second.returnType == "void")) {
                        signature = fnIt->second.returnType;
                    } else {
                        signature = returnsValue ? "auto" : "void";
                    }
                    signature = mapType(signature);
                    if (templateParams) {
                        std::string tline = "template <";
                        for (std::size_t i = 0; i < node.params.size(); ++i) {
                            if (i) {
                                tline += ", ";
                            }
                            tline += "typename T" + std::to_string(i);
                        }
                        tline += ">";
                        emitIndented(out, indent, tline);
                    }
                    signature += " " + node.name + "(";
                    if (hasParams) {
                        for (std::size_t i = 0; i < node.params.size(); ++i) {
                            if (i > 0) {
                                signature += ", ";
                            }
                            const std::string paramName = sanitizePythonIdentifier(node.params[i]);
                            const std::string paramType = typedParams ? mapType(fnIt->second.paramTypes[i]) : ("T" + std::to_string(i));
                            signature += paramType + " " + (paramName.empty() ? ("arg" + std::to_string(i)) : paramName);
                        }
                    }
                    signature += ")";
                    const std::string prefix = node.cppSpecifiers.empty() ? "" : (node.cppSpecifiers + " ");
                    emitIndented(out, indent, prefix + signature + " {");
                    const auto fnVars = inferHoistedVars(node.body);
                    std::unordered_set<std::string> paramNames;
                    for (const auto &p : node.params) {
                        const std::string n = sanitizePythonIdentifier(p);
                        if (!n.empty()) {
                            paramNames.insert(n);
                        }
                    }
                    std::vector<std::string> keys;
                    keys.reserve(fnVars.size());
                    for (const auto &kv : fnVars) {
                        if (!kv.second.type.empty() && kv.second.type != "auto" && kv.second.mustHoist &&
                            paramNames.count(kv.first) == 0) {
                            keys.push_back(kv.first);
                        }
                    }
                    std::sort(keys.begin(), keys.end());
                    for (const auto &k : keys) {
                        emitIndented(out, indent + 4, mapType(fnVars.at(k).type) + " " + k + ";");
                    }
                    emitBlock(node.body, indent + 4, {}, fnVars);
                    emitIndented(out, indent, "}\n");
                    break;
                }
                case Node::Type::If:
                    emitIndented(out, indent, "if (" + toCppCondition(node.expression) + ") {");
                    emitBlock(node.body, indent + 4, declared, hoistedVars);
                    for (const auto &elifNode : node.elifs) {
                        emitIndented(out, indent, "} else if (" + toCppCondition(elifNode.expression) + ") {");
                        emitBlock(elifNode.body, indent + 4, declared, hoistedVars);
                    }
                    if (!node.elseBody.empty()) {
                        emitIndented(out, indent, "} else {");
                        emitBlock(node.elseBody, indent + 4, declared, hoistedVars);
                    }
                    emitIndented(out, indent, "}");
                    break;
                case Node::Type::For: {
                    std::string header;
                    if (node.forStyle == Node::ForStyle::Range) {
                        const auto argCount = node.rangeArgs.size();
                        const std::string &var = node.name.empty() ? std::string("i") : node.name;
                        if (argCount == 1) {
                            header = "for (int " + var + " = 0; " + var + " < " + toCppExpr(node.rangeArgs[0]) + "; ++" + var + ")";
                        } else if (argCount == 2) {
                            header = "for (int " + var + " = " + toCppExpr(node.rangeArgs[0]) + "; " + var + " < " +
                                     toCppExpr(node.rangeArgs[1]) + "; ++" + var + ")";
                        } else if (argCount == 3) {
                            header = "for (int " + var + " = " + toCppExpr(node.rangeArgs[0]) + "; " + var + " < " +
                                     toCppExpr(node.rangeArgs[1]) + "; " + var + " += " + toCppExpr(node.rangeArgs[2]) + ")";
                        } else {
                            header = "for (int " + var + " = 0; " + var + " < 0; ++" + var + ")";
                        }
                    } else if (node.forStyle == Node::ForStyle::Iterable) {
                        const std::string var = node.name.empty() ? "item" : node.name;
                        header = "for (auto " + var + " : " + toCppExpr(node.expression) + ")";
                    } else {
                        header = "for (" + toCppExpr(node.init) + "; " + toCppExpr(node.condition) + "; " + toCppExpr(node.increment) +
                                 ")";
                    }
                    emitIndented(out, indent, header + " {");
                    emitBlock(node.body, indent + 4, declared, hoistedVars);
                    emitIndented(out, indent, "}");
                    break;
                }
                case Node::Type::While:
                    emitIndented(out, indent, "while (" + toCppCondition(node.expression) + ") {");
                    emitBlock(node.body, indent + 4, declared, hoistedVars);
                    emitIndented(out, indent, "}");
                    break;
                case Node::Type::Print: {
                    const auto args = splitTopLevelArgs(node.expression);
                    std::string chain = coutName;
                    for (std::size_t i = 0; i < args.size(); ++i) {
                        if (i > 0) {
                            chain += " << " + spaceLiteral;
                        }
                        if (needsPyToString) {
                            chain += " << py_to_string(" + toCppExpr(args[i]) + ")";
                        } else {
                            chain += " << " + toCppExpr(args[i]);
                        }
                    }
                    chain += " << std::endl;";
                    emitIndented(out, indent, chain);
                    break;
                }
                case Node::Type::Return:
                    if (node.expression.empty()) {
                        emitIndented(out, indent, "return;");
                    } else {
                        emitIndented(out, indent, "return " + toCppExpr(node.expression) + ";");
                    }
                    break;
                case Node::Type::VarDecl: {
                    const auto hoistedIt = hoistedVars.find(node.varName);
                    const bool hasKnownType =
                        (hoistedIt != hoistedVars.end() && !hoistedIt->second.type.empty() && hoistedIt->second.type != "auto");
                    const bool mustHoist = (hasKnownType && hoistedIt->second.mustHoist);
                    const bool firstHere = declared.insert(node.varName).second;
                    if (node.isArray) {
                        const std::string contents = toCppExpr(listInitForCpp(node.initializer));
                        if (mustHoist) {
                            emitIndented(out, indent, node.varName + " = {" + contents + "};");
                        } else {
                            if (firstHere && hasKnownType && hoistedIt->second.type == "List") {
                                emitIndented(out, indent,
                                            "List " + node.varName + " = " + listExprAsListValue(node.initializer) + ";");
                            } else if (firstHere && hasKnownType) {
                                emitIndented(out, indent,
                                             mapType(hoistedIt->second.type) + " " + node.varName + " = {" + contents + "};");
                            } else if (firstHere) {
                                const std::string elementType = inferElementType(contents);
                                if (elementType.empty() && needsValue) {
                                    emitIndented(out, indent,
                                                "List " + node.varName + " = " + listExprAsListValue(node.initializer) + ";");
                                } else {
                                    const std::string type =
                                        elementType.empty() ? "auto" : ("std::vector<" + mapType(elementType) + ">");
                                    emitIndented(out, indent, type + " " + node.varName + " = {" + contents + "};");
                                }
                            } else {
                                const std::string elementType = inferElementType(contents);
                                if (elementType.empty() && needsValue) {
                                    emitIndented(out, indent, node.varName + " = " + listExprAsListValue(node.initializer) + ";");
                                } else {
                                    emitIndented(out, indent, node.varName + " = {" + contents + "};");
                                }
                            }
                        }
                    } else {
                        const std::string init = toCppExpr(node.initializer);
                        if (mustHoist) {
                            emitIndented(out, indent, node.varName + " = " + init + ";");
                        } else if (firstHere && hasKnownType) {
                            emitIndented(out, indent, mapType(hoistedIt->second.type) + " " + node.varName + " = " + init + ";");
                        } else if (firstHere) {
                            const std::string t = inferScalarType(init);
                            emitIndented(out, indent, mapType(t) + " " + node.varName + " = " + init + ";");
                        } else {
                            emitIndented(out, indent, node.varName + " = " + init + ";");
                        }
                    }
                    break;
                }
                case Node::Type::Expr:
                    if (node.expression.empty()) {
                        emitIndented(out, indent, ";");
                        break;
                    }
                    {
                        std::string listName;
                        std::string argExpr;
                        if (parsePythonListAppend(node.expression, listName, argExpr)) {
                            const auto it = hoistedVars.find(listName);
                            const bool isValueList = (it != hoistedVars.end() && it->second.type == "List");
                            if (isValueList) {
                                emitIndented(out, indent, listName + ".push_back(Value(" + toCppExpr(argExpr) + "));");
                            } else {
                                emitIndented(out, indent, listName + ".push_back(" + toCppExpr(argExpr) + ");");
                            }
                            break;
                        }
                        if (parsePythonListClear(node.expression, listName)) {
                            emitIndented(out, indent, listName + ".clear();");
                            break;
                        }
                        const std::string expr = toCppExpr(node.expression);
                        if (!expr.empty() && (expr.back() == ';' || expr.back() == '}')) {
                            emitIndented(out, indent, expr);
                    } else {
                            emitIndented(out, indent, expr + ';');
                        }
                    }
                    break;
                case Node::Type::Break:
                    emitIndented(out, indent, "break;");
                    break;
                case Node::Type::Continue:
                    emitIndented(out, indent, "continue;");
                    break;
                case Node::Type::Pass:
                    emitIndented(out, indent, ";");
                    break;
                }
            }
        };

    std::vector<Node> functions;
    std::vector<Node> mainNodes;
    for (const auto &n : nodes) {
        if (n.type == Node::Type::Function) {
            functions.push_back(n);
        } else {
            mainNodes.push_back(n);
        }
    }

    if (!functions.empty()) {
        emitBlock(functions, 0, {}, {});
        out << "\n";
    }

    out << "int main() {\n";
    if (useWideStrings) {
        emitIndented(out, 4, "_setmode(_fileno(stdout), _O_U16TEXT);");
        emitIndented(out, 4, "_setmode(_fileno(stdin), _O_U16TEXT);");
    }
    const auto mainVars = inferHoistedVars(mainNodes);
    std::vector<std::string> mainKeys;
    mainKeys.reserve(mainVars.size());
    for (const auto &kv : mainVars) {
        if (!kv.second.type.empty() && kv.second.type != "auto" && kv.second.mustHoist) {
            mainKeys.push_back(kv.first);
        }
    }
    std::sort(mainKeys.begin(), mainKeys.end());
    for (const auto &k : mainKeys) {
        emitIndented(out, 4, mapType(mainVars.at(k).type) + " " + k + ";");
    }
    emitBlock(mainNodes, 4, {}, mainVars);
    if (!hasReturnValue(mainNodes)) {
        emitIndented(out, 4, "return 0;");
    }
    out << "}\n";

    return out.str();
}

} // анонимное пространство имён

std::string generateCpp(const std::vector<Node> &nodes) {
    if (needsDynamicValueForPythonToCpp(nodes)) {
        return generateCppDynamic(nodes);
    }
    bool needsDynamicFromFns = false;
    const auto staticFns = inferStaticFunctions(nodes, needsDynamicFromFns);
    return generateCppStatic(nodes, staticFns);
}

std::string generatePython(const std::vector<Node> &nodes) {
    std::ostringstream out;

    using TypeMap = std::unordered_map<std::string, std::string>;
    using StringStreamMap = std::unordered_map<std::string, std::string>;

    std::function<void(const std::vector<Node> &, int, TypeMap &, StringStreamMap &)> emitBlock =
        [&](const std::vector<Node> &block, int indent, TypeMap &varTypes, StringStreamMap &stringstreamSources) {
            if (block.empty()) {
                if (indent > 0) {
                    out << std::string(indent, ' ') << "pass\n";
                }
                return;
            }
            for (std::size_t idx = 0; idx < block.size(); ++idx) {
                const auto &node = block[idx];
                const std::string pad(indent, ' ');
                switch (node.type) {
                case Node::Type::Function: {
                    out << pad << "def " << node.name << "(";
                    for (std::size_t i = 0; i < node.params.size(); ++i) {
                        if (i > 0) {
                            out << ", ";
                        }
                        const std::string name = extractCppParamName(node.params[i]);
                        out << (name.empty() ? ("arg" + std::to_string(i)) : name);
                    }
                    out << "):\n";
                    TypeMap fnTypes;
                    StringStreamMap fnStreams;
                    emitBlock(node.body, indent + 4, fnTypes, fnStreams);
                    out << "\n";
                    break;
                }
                case Node::Type::If:
                    out << pad << "if " << translateCppExprToPython(node.expression) << ":\n";
                    emitBlock(node.body, indent + 4, varTypes, stringstreamSources);
                    for (const auto &elifNode : node.elifs) {
                        out << pad << "elif " << translateCppExprToPython(elifNode.expression) << ":\n";
                        emitBlock(elifNode.body, indent + 4, varTypes, stringstreamSources);
                    }
                    if (!node.elseBody.empty()) {
                        out << pad << "else:\n";
                        emitBlock(node.elseBody, indent + 4, varTypes, stringstreamSources);
                    }
                    break;
                case Node::Type::For: {
                    if (node.forStyle == Node::ForStyle::Classic) {
                        const std::string init = stripTrailingSemicolon(node.init);
                        const std::string condition = stripTrailingSemicolon(node.condition);
                        const std::string increment = stripTrailingSemicolon(node.increment);

                        if (!init.empty()) {
                            std::smatch initMatch;
                            if (std::regex_match(init, initMatch,
                                                 std::regex(R"((?:[\w:<>*&\s]+?\s+)?(\w+)\s*=\s*(.+))"))) {
                                out << pad << initMatch[1] << " = "
                                    << translateCppExprToPython(trim(std::string(initMatch[2]))) << "\n";
                            } else {
                                out << pad << translateCppStatementToPython(init, varTypes) << "\n";
                            }
                        }

                        const std::string whileCond = condition.empty() ? "True" : translateCppExprToPython(condition);
                        out << pad << "while " << whileCond << ":\n";
                        emitBlock(node.body, indent + 4, varTypes, stringstreamSources);

                        if (!increment.empty()) {
                            std::smatch incMatch;
                            const std::string inc = trim(increment);
                            if (std::regex_match(inc, incMatch, std::regex(R"(\+\+(\w+))"))) {
                                out << pad << "    " << incMatch[1] << " += 1\n";
                            } else if (std::regex_match(inc, incMatch, std::regex(R"((\w+)\+\+)"))) {
                                out << pad << "    " << incMatch[1] << " += 1\n";
                            } else if (std::regex_match(inc, incMatch, std::regex(R"(--(\w+))"))) {
                                out << pad << "    " << incMatch[1] << " -= 1\n";
                            } else if (std::regex_match(inc, incMatch, std::regex(R"((\w+)--)"))) {
                                out << pad << "    " << incMatch[1] << " -= 1\n";
                            } else {
                                out << pad << "    " << translateCppStatementToPython(inc, varTypes) << "\n";
                            }
                        }
                        break;
                    }

                    if (node.forStyle == Node::ForStyle::Range) {
                        out << pad << "for " << (node.name.empty() ? "i" : node.name) << " in range(";
                        for (std::size_t i = 0; i < node.rangeArgs.size(); ++i) {
                            if (i > 0) {
                                out << ", ";
                            }
                            out << node.rangeArgs[i];
                        }
                        out << "):\n";
                    } else {
                        out << pad << "for " << (node.name.empty() ? "item" : node.name) << " in "
                            << (node.expression.empty() ? "[]" : translateCppExprToPython(node.expression)) << ":\n";
                    }
                    emitBlock(node.body, indent + 4, varTypes, stringstreamSources);
                    break;
                }
                case Node::Type::While: {
                    std::smatch ws;
                    const std::string cond = trim(node.expression);
                    if (std::regex_match(cond, ws, std::regex(R"((\w+)\s*>>\s*(\w+))"))) {
                        const auto it = stringstreamSources.find(std::string(ws[1]));
                        if (it != stringstreamSources.end() && !it->second.empty()) {
                            out << pad << "for " << ws[2] << " in " << it->second << ".split():\n";
                            emitBlock(node.body, indent + 4, varTypes, stringstreamSources);
                            break;
                        }
                    }
                    out << pad << "while " << translateCppExprToPython(node.expression) << ":\n";
                    emitBlock(node.body, indent + 4, varTypes, stringstreamSources);
                    break;
                }
                case Node::Type::Print: {
                    const std::string line = stripTrailingSemicolon(node.expression);
                    const auto coutPos =
                        (line.find("std::cout") != std::string::npos) ? line.find("std::cout") : line.find("std::wcout");
                    const auto firstShift = (coutPos == std::string::npos) ? std::string::npos : line.find("<<", coutPos);
                    if (firstShift != std::string::npos) {
                        bool endsWithNewline = (line.find("std::endl") != std::string::npos);
                        std::string expr = trim(line.substr(firstShift + 2));
                        const auto endlPos = expr.find("std::endl");
                        if (endlPos != std::string::npos) {
                            const auto shiftPos = expr.rfind("<<", endlPos);
                            if (shiftPos != std::string::npos) {
                                expr = trim(expr.substr(0, shiftPos));
                            } else {
                                expr = trim(expr.substr(0, endlPos));
                            }
                        }
                        expr = stripTrailingSemicolon(expr);
                        // Пытаемся разобрать цепочку `<<` в аргументы функции `print()`.
                        std::vector<std::string> args;
                        std::string cur;
                        bool inS = false;
                        bool inD = false;
                        bool esc = false;
                        for (std::size_t i = 0; i < expr.size(); ++i) {
                            const char c = expr[i];
                            if (esc) {
                                cur.push_back(c);
                                esc = false;
                                continue;
                            }
                            if (c == '\\') {
                                cur.push_back(c);
                                esc = true;
                                continue;
                            }
                            if (!inD && c == '\'') {
                                inS = !inS;
                                cur.push_back(c);
                                continue;
                            }
                            if (!inS && c == '"') {
                                inD = !inD;
                                cur.push_back(c);
                                continue;
                            }
                            if (!inS && !inD && i + 1 < expr.size() && expr[i] == '<' && expr[i + 1] == '<') {
                                const std::string t = stripTrailingSemicolon(trim(cur));
                                if (!t.empty()) {
                                    args.push_back(t);
                                }
                                cur.clear();
                                ++i;
                                continue;
                            }
                            cur.push_back(c);
                        }
                        const std::string t = stripTrailingSemicolon(trim(cur));
                        if (!t.empty()) {
                            args.push_back(t);
                        }
                        if (args.size() > 1) {
                            out << pad << "print(";
                            bool first = true;
                            for (std::size_t i = 0; i < args.size(); ++i) {
                                const auto &arg = args[i];
                                const std::string raw = stripTrailingSemicolon(trim(arg));
                                std::string unwrapped =
                                    translateCppExprToPython(unwrapPyToString(unwrapValueConstructor(raw)));
                                if (unwrapped == "\" \"" || unwrapped == "' '") {
                                    continue;
                                }
                                if (i + 1 == args.size() && stripTrailingNewlineEscapeFromStringLiteral(unwrapped)) {
                                    endsWithNewline = true;
                                }
                                if (!first) {
                                    out << ", ";
                                }
                                first = false;
                                out << unwrapped;
                            }
                            if (!endsWithNewline) {
                                out << ", end=\"\"";
                            }
                            out << ")\n";
                        } else {
                            std::string single =
                                translateCppExprToPython(unwrapPyToString(unwrapValueConstructor(trim(expr))));
                            if (stripTrailingNewlineEscapeFromStringLiteral(single)) {
                                endsWithNewline = true;
                            }
                            out << pad << "print(" << single;
                            if (!endsWithNewline) {
                                out << ", end=\"\"";
                            }
                            out << ")\n";
                        }
                    } else {
                        const auto args = splitTopLevelArgs(node.expression);
                        out << pad << "print(";
                        for (std::size_t i = 0; i < args.size(); ++i) {
                            if (i > 0) {
                                out << ", ";
                            }
                            out << translateCppExprToPython(unwrapPyToString(unwrapValueConstructor(args[i])));
                        }
                        out << ")\n";
                    }
                    break;
                }
                case Node::Type::Return:
                    if (node.expression.empty()) {
                        out << pad << "return\n";
                    } else {
                        out << pad << "return " << translateCppExprToPython(node.expression) << "\n";
                    }
                    break;
                case Node::Type::VarDecl: {
                    varTypes[node.varName] = node.varType;

                    if (node.varType.find("stringstream") != std::string::npos) {
                        stringstreamSources[node.varName] = translateCppExprToPython(node.initializer);
                        break;
                    }

                    std::string init = node.initializer;
                    if (node.isArray) {
                        if (!init.empty() && init.front() == '{' && init.back() == '}') {
                            init = init.substr(1, init.size() - 2);
                        }
                        if (!init.empty() && init.front() == '[' && init.back() == ']') {
                            init = init.substr(1, init.size() - 2);
                        }
                        out << pad << node.varName << " = [" << translateCppExprToPython(init) << "]\n";
                    } else {
                        if (trim(init).empty()) {
                            break;
                        }
                        out << pad << node.varName << " = " << translateCppExprToPython(init) << "\n";
                    }
                    break;
                }
                case Node::Type::Expr:
                    out << pad << translateCppStatementToPython(node.expression, varTypes) << "\n";
                    break;
                case Node::Type::Break:
                    out << pad << "break\n";
                    break;
                case Node::Type::Continue:
                    out << pad << "continue\n";
                    break;
                case Node::Type::Pass:
                    out << pad << "pass\n";
                    break;
                }
            }
        };

    TypeMap types;
    StringStreamMap stringstreams;
    emitBlock(nodes, 0, types, stringstreams);
    return out.str();
}

std::string translatePythonToCpp(const std::string &code) {
    const auto ast = parsePython(code);
    return generateCpp(ast);
}

std::string translateCppToPython(const std::string &code) {
    const auto ast = parseCpp(code);
    return generatePython(ast);
}

} // пространство имён translator
