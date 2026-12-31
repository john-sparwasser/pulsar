#include "internal.hpp"
#include <cmath>
#include <regex>
namespace pulsar {
namespace {
string define_name(Reader &r) {
    bool percent = r.take('%');
    return (percent ? "%" : "") + r.name();
}
bool condition(Reader &r, const map<string, int> &defines, string kind) {
    r.skip();
    auto key = define_name(r);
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
                auto q = r.quoted(true);
                auto i = q.find('=');
                if (i != string::npos && i) {
                    // Spaces around the equals sign align definitions, even in a hex operand.
                    auto key = q.substr(0, i);
                    key.resize(key.find_last_not_of(" \t") + 1);
                    if (key.empty()) r.error("empty replacement name");
                    auto value = q.substr(i + 1);
                    value.erase(0, value.find_first_not_of(" \t"));
                    if (values.size() >= 512 && !values.contains(key)) fail("too many replacements");
                    values[key] = std::move(value);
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
                // Nested definitions can replace the current value during expansion.
                const string replacement = *value;
                expand(replacement, depth + 1);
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
            r.quoted(true);
        else if (r.take('#')) {
            if (!r.digit() && std::isalpha((unsigned char)r.peek())) {
                auto key = r.name();
                // A one-letter macro must not rewrite a trailing parser directive.
                if (key == "amk" || key == "am4" || key == "amm") {
                    if (active.back()) {
                        repl.expand(line);
                        line.clear();
                        repl.output += src.substr(start, r.pos - start);
                    }
                    continue;
                }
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
                        auto name = define_name(args);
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
    int length = 24, octave = 4, transpose = 0;
    Bytes volume;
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
            int n = r.number(127);
            out.push_back(0xda);
            if (r.take(',')) {
                r.take('$');
                int noise = r.number(31, 0, 16, 2);
                out.push_back(128 | noise);
            }
            out.push_back(n);
        } else if ((c >= 'a' && c <= 'g') || c == 'r' || c == '^') {
            int pitch = c == 'r'   ? 199
                        : c == '^' ? 198
                                   : 128 + 12 * (octave - 1) + transpose +
                                         int(string_view("c d ef g a b").find(c)) +
                                         (r.take('+')   ? 1
                                          : r.take('-') ? -1
                                                        : 0);
            if (c != 'r' && c != '^' && (pitch < 128 || pitch >= 198)) r.error("effect pitch out of range");
            double n = r.take('=') ? r.number(65535) : r.digit() ? 192.0 / r.number(192, 1) : length;
            double dotted = n;
            while (r.take('.'))
                n += (dotted /= 2);
            int ticks = std::nearbyint(triplet ? n * 2 / 3 : n);
            while (ticks > 0) {
                out.push_back(std::min(127, ticks));
                append(out, volume);
                volume.clear();
                out.push_back(pitch);
                if (pitch != 199) pitch = 198;
                ticks -= 127;
            }
        } else if (c == 'o')
            octave = r.number(6, 1);
        else if (c == 'h')
            transpose = r.number(127, -128);
        else if (c == '<' || c == '>') {
            octave += c == '>' ? 1 : -1;
            if (octave < 1 || octave > 6) r.error("effect octave out of range");
        } else if (c == 'v') {
            volume = {uint8_t(r.number(127))};
            if (r.take(',')) volume.push_back(r.number(127));
        } else
            r.error("unsupported effect command");
    }
    if (!no_end) out.push_back(0);
    return out;
}
} // namespace pulsar
