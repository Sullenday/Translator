#ifndef TRANSLATOR_HPP
#define TRANSLATOR_HPP

#include <stdexcept>
#include <string>
#include <vector>

namespace translator {

struct Node {
    enum class Type { Function, If, For, While, Print, Expr, Return, VarDecl, Break, Continue, Pass };
    enum class ForStyle { Range, Iterable, Classic };

    Type type;
    std::string name;
    std::string expression;
    std::string returnType;
    std::string cppSpecifiers; // спецификаторы для C++-сигнатуры (например: "static inline")
    std::string varType;
    std::string varName;
    std::string initializer;
    bool isArray = false;
    bool isDeclaration = true;
    bool hasElse = false;
    std::vector<std::string> params;
    std::vector<std::string> paramTypeHints; // опциональные типы параметров (из аннотаций Python)
    std::vector<Node> body;
    std::vector<Node> elifs;
    std::vector<Node> elseBody;

    // Поля, специфичные для циклов:
    // - аргументы Python `range(...)`
    // - части заголовка обычного C++ `for (инициализация; условие; шаг)`
    ForStyle forStyle = ForStyle::Iterable;
    std::vector<std::string> rangeArgs;
    std::string init;
    std::string condition;
    std::string increment;
};

// Парсит ограниченное подмножество Python в AST.
std::vector<Node> parsePython(const std::string &code);

// Парсит ограниченное подмножество C++ в AST.
std::vector<Node> parseCpp(const std::string &code);

// Генерирует C++ код из AST.
std::string generateCpp(const std::vector<Node> &nodes);

// Генерирует Python код из AST.
std::string generatePython(const std::vector<Node> &nodes);

std::string translatePythonToCpp(const std::string &code);
std::string translateCppToPython(const std::string &code);

} // пространство имён translator


#endif // TRANSLATOR_HPP
