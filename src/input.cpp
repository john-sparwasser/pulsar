#include "internal.hpp"
#include <cmath>
#include <regex>
namespace pulsar {
namespace {
bool condition(Reader &r, const map<string, int> &defines, string kind) {
    r.skip();
    auto key = r.name();
    if (kind == "ifdef") return defines.contains(key);
    if (kind == "ifndef") return !defines.contains(key);
    int a = defines.contains(key) ? defines.at(key) : 0;
    r.skip();
    char op = r.next();
    bool eq = r.take('=');
    r.skip();
    int b = r.number(1000000000, -1000000000);
    if (!defines.contains(key)) return false;
    switch (op) {
    case '=':
        return a == b;
    case '!':
        return a != b;
    case '<':
        return eq ? a <= b : a < b;
    case '>':
        return eq ? a >= b : a > b;
    default:
        r.error("unknown comparison");
    }
}
struct Replacements {
    map<string, string> values;
    string output;
    size_t budget = 8 * 1024 * 1024;
    void expand(string_view text, int depth = 0) {
        if (depth > 32 || text.size() > budget) fail("replacement expansion limit exceeded");
        budget -= text.size();
        if (values.empty() && text.find('"') == text.npos) {
            output += text;
            return;
        }
        Reader r{text};
        while (!r.end()) {
            if (r.peek() == '"') {
                auto start = r.pos;
                auto q = r.quoted();
                auto i = q.find('=');
                if (i != string::npos && i && depth == 0) {
                    if (values.size() >= 512) fail("too many replacements");
                    values[q.substr(0, i)] = q.substr(i + 1);
                    output += ' ';
                } else
                    output += text.substr(start, r.pos - start);
                continue;
            }
            size_t longest = 0;
            const string *value = nullptr;
            for (auto &[key, v] : values) {
                if (key.size() > longest && text.substr(r.pos).starts_with(key)) {
                    longest = key.size();
                    value = &v;
                }
            }
            if (value) {
                expand(*value, depth + 1);
                r.pos += longest;
            } else
                output += r.next();
        }
    }
};
} // namespace
string preprocess(string_view src) {
    if (src.starts_with("\xef\xbb\xbf")) src.remove_prefix(3);
    if (src.size() > 8 * 1024 * 1024) fail("source exceeds 8 MiB");
    if (src.find('\0') != src.npos) fail("unexpected NUL byte");
    Replacements repl;
    map<string, int> defines;
    vector<bool> active{true};
    Reader r{src};
    string line;
    while (!r.end()) {
        if (r.take('\n')) {
            repl.expand(line);
            line.clear();
            repl.output += '\n';
            continue;
        }
        if (r.take(';')) {
            while (!r.end() && r.peek() != '\n')
                r.next();
            continue;
        }
        auto start = r.pos;
        if (r.peek() == '"')
            r.quoted();
        else if (r.take('#')) {
            if (!r.digit() && std::isalpha((unsigned char)r.peek())) {
                auto key = r.name();
                if (key == "if" || key == "ifdef" || key == "ifndef") {
                    bool test = condition(r, defines, key);
                    active.push_back(active.back() && test);
                    continue;
                }
                if (key == "endif") {
                    if (active.size() == 1) r.error("unmatched #endif");
                    active.pop_back();
                    continue;
                }
                if (key == "else") {
                    if (active.size() == 1) r.error("unmatched #else");
                    active.back() = active[active.size() - 2] && !active.back();
                    continue;
                }
                if (key == "define" || key == "undef" || key == "error") {
                    auto end = src.find('\n', r.pos);
                    Reader args{src.substr(r.pos, end - r.pos)};
                    if (active.back()) {
                        if (key == "error") r.error(string(args.s));
                        args.skip();
                        auto name = args.name();
                        args.skip();
                        if (key == "undef")
                            defines.erase(name);
                        else
                            defines[name] = args.end() ? 1 : args.number(1000000000, -1000000000);
                    }
                    r.pos += args.s.size();
                    continue;
                }
            }
        } else
            r.next();
        if (active.back()) line += src.substr(start, r.pos - start);
    }
    if (active.size() != 1) r.error("missing #endif");
    repl.expand(line);
    return std::move(repl.output);
}

// Only the pause flag has a direct equivalent in the Pipe Dream driver.
// Never pass arbitrary source from an effect to the assembler.
static string translate_pause(const string &source) {
    static const std::regex definition(R"(#asm\s+(\w+)\s*\{([^}]*)\})");
    static const std::regex call(R"(#jsr\s+(\w+))");
    static const std::regex pause(R"(inc\s+a[^!]*!PauseMusic)");
    map<string, string> replacements;
    for (std::sregex_iterator it(source.begin(), source.end(), definition), end; it != end; ++it) {
        string body = (*it)[2].str();
        if (body.find("!PauseMusic") == string::npos) fail("unsupported inline assembly in effect");
        replacements[(*it)[1].str()] = std::regex_search(body, pause) ? " $FD $01 " : " $FD $00 ";
    }
    string text = std::regex_replace(source, definition, " ");
    string result;
    size_t pos = 0;
    for (std::sregex_iterator it(text.begin(), text.end(), call), end; it != end; ++it) {
        auto name = (*it)[1].str();
        if (!replacements.contains(name)) fail("unsupported #jsr " + name);
        result += text.substr(pos, it->position() - pos) + replacements.at(name);
        pos = it->position() + it->length();
    }
    return result + text.substr(pos);
}
Bytes compile_effect(string_view source, bool no_end) {
    auto input = preprocess(source);
    if (input.find('#') != string::npos) input = translate_pause(input);
    Reader r{input};
    Bytes out;
    int length = 24;
    bool triplet = false;
    while (true) {
        r.skip();
        if (r.end()) break;
        char c = lower(r.next());
        if (out.size() > 65535) r.error("effect exceeds ARAM");
        if (c == '$')
            out.push_back(r.hex());
        else if (c == '{')
            triplet = true;
        else if (c == '}')
            triplet = false;
        else if (c == 'l')
            length = 192 / r.number(192, 1);
        else if (c == '@') {
            int n = r.number();
            out.push_back(0xda);
            if (r.take(',')) {
                int noise = r.digit() ? r.number(127) : 0;
                while (std::isxdigit((unsigned char)r.peek()))
                    r.next();
                out.push_back(128 | noise);
            }
            out.push_back(n);
        } else if ((c >= 'a' && c <= 'g') || c == 'r' || c == '^') {
            int pitch = c == 'r'   ? 199
                        : c == '^' ? 198
                                   : 164 + int(string_view("c d ef g a b").find(c)) +
                                         (r.take('+')   ? 1
                                          : r.take('-') ? -1
                                                        : 0);
            double n = r.take('=') ? r.number(65535) : r.digit() ? 192.0 / r.number(192, 1) : length;
            double dotted = n;
            while (r.take('.'))
                n += (dotted /= 2);
            int ticks = std::nearbyint(triplet ? n * 2 / 3 : n);
            do {
                emit(out, {std::min(127, ticks), pitch});
                pitch = 198;
                ticks -= 127;
            } while (ticks > 0);
        } else if (c == 'q')
            r.hex();
        else if (c == 'v' || c == 'o' || c == 'h') {
            r.number(255, -128);
            if (c == 'v' && r.take(',')) r.number();
        } else if (c != '>' && c != '<' && c != '&')
            r.error("unsupported effect command");
    }
    if (!no_end) out.push_back(0);
    return out;
}
} // namespace pulsar
