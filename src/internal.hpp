#pragma once
#include "pulsar/music.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <stdexcept>
namespace pulsar {
namespace fs = std::filesystem;
using std::map;
using std::string;
using std::string_view;
using std::vector;
[[noreturn]] inline void fail(const string &message) {
    throw std::runtime_error(message);
}
inline char lower(char c) {
    return std::tolower((unsigned char)c);
}
inline string lowercase(string s) {
    for (char &c : s)
        c = lower(c);
    return s;
}
inline int word(const Bytes &v, size_t at) {
    return v.at(at) | (v.at(at + 1) << 8);
}
inline void put(Bytes &v, size_t at, int n) {
    v.at(at) = n;
    v.at(at + 1) = n >> 8;
}
inline void emit(Bytes &v, std::initializer_list<int> bytes) {
    for (int i : bytes)
        v.push_back(i);
}
inline void append(Bytes &v, const Bytes &b) {
    v.insert(v.end(), b.begin(), b.end());
}
struct Reader {
    string_view s;
    size_t pos = 0;
    bool end() const { return pos >= s.size(); }
    char peek() const { return end() ? 0 : s[pos]; }
    bool digit() const { return peek() >= '0' && peek() <= '9'; }
    [[noreturn]] void error(const string &msg) const {
        auto before = s.substr(0, pos);
        fail(std::to_string(1 + std::count(before.begin(), before.end(), '\n')) + ":" +
             std::to_string(pos - before.rfind('\n')) + ": " + msg);
    }
    char next() {
        if (end()) error("unexpected end of input");
        return s[pos++];
    }
    bool take(char c) {
        if (peek() != c) return false;
        ++pos;
        return true;
    }
    void require(char c) {
        if (!take(c)) error(string("expected '") + c + "'");
    }
    void skip() {
        while (std::isspace((unsigned char)peek()) || peek() == '|')
            ++pos;
    }
    [[nodiscard]] int number(int max = 255, int min = 0, int radix = 10, size_t digits = 10) {
        int n = 0;
        auto token = s.substr(pos, digits);
        auto [p, e] = std::from_chars(token.data(), token.data() + token.size(), n, radix);
        if (e != std::errc{} || n < min || n > max)
            error("expected number in " + std::to_string(min) + ".." + std::to_string(max));
        pos += p - token.data();
        return n;
    }
    [[nodiscard]] int hex() { return number(255, 0, 16, 2); }
    [[nodiscard]] int byte() {
        skip();
        require('$');
        return hex();
    }
    string name(bool group = false) {
        auto from = pos;
        while (std::isalnum((unsigned char)peek()) || peek() == '_' || (group && peek() == '-'))
            ++pos;
        if (from == pos) error("expected name");
        return lowercase(string(s.substr(from, pos - from)));
    }
    string quoted(bool escapes = false) {
        skip();
        require('"');
        string value;
        bool replacement = false;
        while (peek() != '"' && peek() != '\n') {
            if (escapes && peek() == '=') replacement = true;
            if (replacement && s.substr(pos, 2) == "\\\"") ++pos;
            value += next();
        }
        require('"');
        return value;
    }
};
string preprocess(string_view source);
Bytes read(const fs::path &path);
Bytes read_sample(const fs::path &file);
string text(const fs::path &path);
fs::path resource(const fs::path &root, string name);
fs::path track_path(const Project &project, const Track &track);
struct Engine {
    Bytes bytes;
    int start;
};
const Engine &engine();
void patch(Bytes &rom, string source, const map<string, Bytes> &files);
void load_stock(Project &project, const Bytes &rom);
struct Image {
    Bytes ram = Bytes(65536);
    int end = 0x400, dir = 0, echo = 0;
    bool globals_echo_free = true;
    map<Bytes, int> samples;
    int add(const Bytes &data, int skip = 0);
    void local(const Project &project, const Song &song, const fs::path &source_dir = {});
};
Image base_image(const Project &project, const Build &build);
} // namespace pulsar
