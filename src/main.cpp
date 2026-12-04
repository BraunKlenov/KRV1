#include <cctype>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <limits>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

struct Value {
    enum class Type { Number, Array, Dictionary };

    Type type = Type::Number;
    std::uint64_t number = 0;
    std::vector<Value> items;
    std::vector<std::pair<std::string, Value>> fields;

    static Value makeNumber(std::uint64_t n) {
        Value v;
        v.type = Type::Number;
        v.number = n;
        return v;
    }

    static Value makeArray(std::vector<Value> values) {
        Value v;
        v.type = Type::Array;
        v.items = std::move(values);
        return v;
    }

    static Value makeDictionary(
        std::vector<std::pair<std::string, Value>> values) {
        Value v;
        v.type = Type::Dictionary;
        v.fields = std::move(values);
        return v;
    }
};

class SyntaxError : public std::runtime_error {
public:
    SyntaxError(const std::string& message, int line, int column)
        : std::runtime_error(message), line(line), column(column) {}

    int line;
    int column;
};

class Parser {
public:
    explicit Parser(const std::string& source) : source_(source) {}

    std::vector<Value> parseProgram() {
        std::vector<Value> values;
        skipTrivia();

        while (!eof()) {
            if (startsWithKeyword("let")) {
                parseDeclaration();
            } else {
                values.push_back(parseValue());
            }
            skipTrivia();
        }

        if (values.empty()) {
            fail("программа не содержит корневого значения");
        }
        return values;
    }

private:
    static constexpr int MAX_DEPTH = 256;

    const std::string& source_;
    std::size_t pos_ = 0;
    int line_ = 1;
    int column_ = 1;
    int depth_ = 0;
    std::map<std::string, Value> constants_;

    bool eof() const { return pos_ >= source_.size(); }
    char current() const { return eof() ? '\0' : source_[pos_]; }
    char look(std::size_t offset) const {
        return pos_ + offset < source_.size() ? source_[pos_ + offset] : '\0';
    }

    void advance() {
        if (eof()) return;
        if (source_[pos_] == '\n') {
            ++line_;
            column_ = 1;
        } else {
            ++column_;
        }
        ++pos_;
    }

    void advance(std::size_t count) {
        while (count-- && !eof()) advance();
    }

    static bool isWhitespace(char c) {
        return c == ' ' || c == '\t' || c == '\n' ||
               c == '\r' || c == '\f' || c == '\v';
    }

    static bool isNameStart(char c) {
        return c == '_' || (c >= 'a' && c <= 'z') ||
               (c >= 'A' && c <= 'Z');
    }

    static bool isNameChar(char c) {
        return isNameStart(c) || (c >= '0' && c <= '9');
    }

    void skipTrivia() {
        while (!eof()) {
            if (isWhitespace(current())) {
                advance();
                continue;
            }

            // По условию комментарий начинается с C в начале строки
            // (перед C допускаются пробелы и табуляция).
            if (current() == 'C' && onlyIndentBeforeCurrent()) {
                while (!eof() && current() != '\n') advance();
                continue;
            }
            break;
        }
    }

    bool onlyIndentBeforeCurrent() const {
        std::size_t p = pos_;
        while (p > 0 && source_[p - 1] != '\n') {
            char c = source_[p - 1];
            if (c != ' ' && c != '\t' && c != '\r') return false;
            --p;
        }
        return true;
    }

    bool startsWithKeyword(const std::string& word) const {
        if (source_.compare(pos_, word.size(), word) != 0) return false;
        return !isNameChar(look(word.size()));
    }

    std::string readName() {
        if (!isNameStart(current())) {
            fail("ожидалось имя, найдено " + describeCurrent());
        }

        std::string name;
        while (isNameChar(current())) {
            name += current();
            advance();
        }
        return name;
    }

    std::string describeCurrent() const {
        if (eof()) return "конец ввода";
        return std::string("'") + current() + "'";
    }

    [[noreturn]] void fail(const std::string& message) const {
        throw SyntaxError(message, line_, column_);
    }

    [[noreturn]] static void failAt(
        const std::string& message, int line, int column) {
        throw SyntaxError(message, line, column);
    }

    void expect(char expected, const std::string& message) {
        if (current() != expected) {
            fail(message + ", найдено " + describeCurrent());
        }
        advance();
    }

    void parseDeclaration() {
        const int declarationLine = line_;
        const int declarationColumn = column_;
        advance(3); // let
        skipTrivia();

        std::string name = readName();
        if (constants_.count(name)) {
            failAt("константа '" + name + "' уже объявлена",
                   declarationLine, declarationColumn);
        }

        skipTrivia();
        expect('=', "ожидался знак '=' после имени константы");
        Value value = parseValue();
        constants_.emplace(name, std::move(value));
    }

    Value parseValue() {
        skipTrivia();
        if (eof()) fail("ожидалось значение, найден конец ввода");

        if (++depth_ > MAX_DEPTH) {
            fail("превышена максимально допустимая глубина вложенности");
        }

        Value result;
        if (current() == '0' && (look(1) == 'b' || look(1) == 'B')) {
            result = parseBinaryNumber();
        } else if (startsWithKeyword("list")) {
            result = parseArray();
        } else if (current() == '{') {
            result = parseDictionary();
        } else if (current() == '[') {
            result = parseConstantReference();
        } else {
            fail("неожиданное значение " + describeCurrent() +
                 "; ожидалось двоичное число, list(...), словарь или [имя]");
        }

        --depth_;
        return result;
    }

    Value parseBinaryNumber() {
        const int startLine = line_;
        const int startColumn = column_;
        advance(2); // 0b / 0B

        if (current() != '0' && current() != '1') {
            failAt("после префикса 0b должно идти хотя бы одна двоичная цифра",
                   startLine, startColumn);
        }

        std::uint64_t value = 0;
        while (current() == '0' || current() == '1') {
            const unsigned digit = static_cast<unsigned>(current() - '0');
            if (value > (std::numeric_limits<std::uint64_t>::max() - digit) / 2) {
                failAt("двоичное число выходит за пределы uint64",
                       startLine, startColumn);
            }
            value = value * 2 + digit;
            advance();
        }

        if (isNameChar(current())) {
            fail("недопустимый символ после двоичного числа");
        }
        return Value::makeNumber(value);
    }

    Value parseArray() {
        advance(4); // list
        skipTrivia();
        expect('(', "после list ожидалась '('");

        std::vector<Value> items;
        skipTrivia();
        if (current() == ')') {
            advance();
            return Value::makeArray(std::move(items));
        }

        while (true) {
            items.push_back(parseValue());
            skipTrivia();

            if (current() == ')') {
                advance();
                break;
            }

            expect(',', "между элементами массива ожидалась ','");
            skipTrivia();
            if (current() == ')') {
                fail("после последнего элемента массива не должно быть запятой");
            }
        }
        return Value::makeArray(std::move(items));
    }

    Value parseDictionary() {
        advance(); // {
        std::vector<std::pair<std::string, Value>> fields;
        std::map<std::string, bool> usedNames;

        skipTrivia();
        if (current() == '}') {
            advance();
            return Value::makeDictionary(std::move(fields));
        }

        while (true) {
            skipTrivia();
            const int keyLine = line_;
            const int keyColumn = column_;
            std::string key = readName();

            if (usedNames.count(key)) {
                failAt("повторяющийся ключ словаря '" + key + "'",
                       keyLine, keyColumn);
            }
            usedNames[key] = true;

            skipTrivia();
            expect('=', "ожидался оператор '=>' после ключа словаря");
            expect('>', "ожидался оператор '=>' после ключа словаря");

            Value value = parseValue();
            fields.emplace_back(std::move(key), std::move(value));

            skipTrivia();
            if (current() == '}') {
                advance();
                break;
            }

            expect(',', "между полями словаря ожидалась ','");
            skipTrivia();
            if (current() == '}') {
                fail("после последнего поля словаря не должно быть запятой");
            }
        }

        return Value::makeDictionary(std::move(fields));
    }

    Value parseConstantReference() {
        const int startLine = line_;
        const int startColumn = column_;
        advance(); // [

        std::string name = readName();
        skipTrivia();
        expect(']', "ожидалась ']' после имени константы");

        auto it = constants_.find(name);
        if (it == constants_.end()) {
            failAt("константа '" + name + "' не объявлена",
                   startLine, startColumn);
        }
        return it->second;
    }
};

static std::string escapeXml(const std::string& input) {
    std::string output;
    for (char c : input) {
        switch (c) {
            case '&':  output += "&amp;";  break;
            case '<':  output += "&lt;";   break;
            case '>':  output += "&gt;";   break;
            case '"':  output += "&quot;"; break;
            case '\'': output += "&apos;"; break;
            default:   output += c;        break;
        }
    }
    return output;
}

static void writeIndent(std::ostream& out, int indent) {
    for (int i = 0; i < indent; ++i) out.put(' ');
}

static void writeValueXml(std::ostream& out, const Value& value, int indent) {
    writeIndent(out, indent);

    if (value.type == Value::Type::Number) {
        out << "<number>" << value.number << "</number>\n";
        return;
    }

    if (value.type == Value::Type::Array) {
        out << "<array>\n";
        for (const Value& item : value.items) {
            writeIndent(out, indent + 2);
            out << "<item>\n";
            writeValueXml(out, item, indent + 4);
            writeIndent(out, indent + 2);
            out << "</item>\n";
        }
        writeIndent(out, indent);
        out << "</array>\n";
        return;
    }

    out << "<dictionary>\n";
    for (const auto& field : value.fields) {
        writeIndent(out, indent + 2);
        out << "<entry name=\"" << escapeXml(field.first) << "\">\n";
        writeValueXml(out, field.second, indent + 4);
        writeIndent(out, indent + 2);
        out << "</entry>\n";
    }
    writeIndent(out, indent);
    out << "</dictionary>\n";
}

static std::string makeXml(const std::vector<Value>& values) {
    std::ostringstream out;
    out << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
    out << "<config>\n";
    for (const Value& value : values) {
        out << "  <value>\n";
        writeValueXml(out, value, 4);
        out << "  </value>\n";
    }
    out << "</config>\n";
    return out.str();
}

int main(int argc, char* argv[]) {
    if (argc != 2) {
        std::cerr << "Использование: confgen <путь-к-выходному-xml-файлу>\n";
        return 2;
    }

    std::ostringstream inputBuffer;
    inputBuffer << std::cin.rdbuf();
    std::string input = inputBuffer.str();

    if (input.compare(0, 3, "\xEF\xBB\xBF") == 0) {
        input.erase(0, 3); // UTF-8 BOM
    }

    try {
        Parser parser(input);
        const std::vector<Value> values = parser.parseProgram();
        const std::string xml = makeXml(values);

        std::ofstream output(argv[1], std::ios::binary);
        if (!output) {
            std::cerr << "Не удалось открыть выходной файл: " << argv[1] << "\n";
            return 2;
        }

        output << xml;
        if (!output) {
            std::cerr << "Ошибка записи в файл: " << argv[1] << "\n";
            return 2;
        }
    } catch (const SyntaxError& error) {
        std::cerr << "Синтаксическая ошибка (строка " << error.line
                  << ", столбец " << error.column << "): "
                  << error.what() << "\n";
        return 1;
    } catch (const std::exception& error) {
        std::cerr << "Ошибка: " << error.what() << "\n";
        return 2;
    }

    return 0;
}
