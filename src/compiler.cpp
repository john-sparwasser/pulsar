#include "internal.hpp"
#include <cmath>
#include <optional>

namespace pulsar {
Bytes Song::link(int address) const {
    if (address < 0 || address > 65535 || bytes.size() > 65536u - address) fail("song exceeds ARAM");
    auto out = bytes;
    for (int p : relocations)
        put(out, p, address + word(bytes, p));
    return out;
}
namespace {
constexpr int stock[] = {0,  1,  2,  3, 4, 7, 8,  9, 5, 10, 11, 1,  16, 12, 13,
                         18, 12, 17, 1, 0, 0, 15, 6, 6, 14, 14, 11, 11, 11, 14};
struct Stream {
    Bytes data;
    int duration = 0, velocity = -1, intro = -1;
    bool slide = false;
    vector<std::pair<int, int>> calls;
    void forget() {
        duration = 0;
        velocity = -1;
    }
    void pointer(int sub) {
        calls.emplace_back(data.size(), sub);
        emit(data, {0, 0});
    }
};
struct Channel {
    Stream main;
    double default_ticks = 24;
    int octave = 4, velocity = 127, instrument = -1, drum = -1;
    std::optional<int> tune;
    int old_gain = 0;
    bool old_release = false;
    bool started = false;
};
struct Parser : Reader {
    const GroupSizes &sizes;
    const GroupFiles &files;
    Song song;
    Bytes instruments, options;
    bool hotpatch = false, uses_echo = false;
    int pad = 0;
    int version = -1, divisor = 1, group_count = 0;
    bool declared = false, louder = false, loop = true, am4 = false, notes = false, selected = false;
    std::array<Channel, 8> channels;
    Channel *ch = &channels[0];
    vector<Stream> subs;
    map<int, int> labels;
    std::optional<int> loop_tune;
    int last = -1;
    map<int, int> gain_code;
    Parser(string_view src, const GroupSizes &g, const GroupFiles &f) : Reader{src}, sizes(g), files(f) {}
    // The target can follow the music. Read it before interpreting version-specific syntax.
    void find_target() {
        Reader r{s};
        int braces = 0;
        while (!r.end()) {
            r.skip();
            if (r.end()) break;
            if (r.peek() == '"') {
                r.quoted();
                continue;
            }
            char token = r.next();
            if (token == '{') ++braces;
            if (token == '}' && braces) --braces;
            if (braces || token != '#' || !std::isalpha((unsigned char)r.peek())) continue;
            auto d = r.name();
            if (d == "amm" || d == "am4") {
                version = 0;
                am4 = d == "am4";
                return;
            }
            if (d == "amk") {
                r.skip();
                r.take('=');
                r.skip();
                version = r.number(4, 1);
                if (version == 3) r.error("use #amk 4 for beta parser 3 syntax");
            }
        }
    }
    Song run() {
        find_target();
        skip();
        while (!end()) {
            if (take('#'))
                directive();
            else if (s.substr(pos, 2) == "(!" && !selected) {
                pos += 2;
                int key = 65536 + number(65535);
                require(')');
                require('[');
                subroutine(key, false, true);
            } else {
                ch->started = true;
                item(ch->main, false, false, false, 0);
            }
            skip();
        }
        if (version < 0) error("missing #amk, #am4 or #amm");
        if (hotpatch && version < 4) error("amk109hotpatch requires #amk 4 or later");
        if (!notes) error("song has no note data");
        if (!declared) song.groups.push_back("default");
        return finish();
    }
    void directive() {
        if (digit()) {
            // Octave and default length continue from the previous channel in the text.
            // AddmusicK 1.0.5 resets them, but #amk songs made for later versions omit them.
            auto &previous = *ch;
            ch = &channels[number(7)];
            if (version) {
                ch->octave = previous.octave;
                ch->default_ticks = previous.default_ticks;
            }
            ch->main.duration = 0;
            selected = true;
            return;
        }
        auto d = name();
        skip();
        if (d == "amk") {
            take('=');
            skip();
            (void)number(4, 1);
        } else if (d == "am4" || d == "amm") {
            return;
        } else if (d == "nspcvtable")
            emit(options, {0xfa, 6, 1});
        else if (d == "louder")
            louder = true;
        else if (d == "path")
            song.path = quoted();
        else if (d == "pad") {
            take('$');
            pad = number(65535, 0, 16);
        } else if (d == "tempoimmunity") {
            emit(selected ? ch->main.data : options, {0xf4, 7});
        } else if (d == "halvetempo") {
            if (selected) error("#halvetempo must precede channel data");
            if (divisor > 127) error("tempo divisor exceeds 255");
            divisor *= 2;
        } else if (d == "option") {
            if (selected) error("#option must precede channel data");
            auto opt = name();
            skip();
            if (opt == "noloop")
                loop = false;
            else if (opt == "smwvtable" || opt == "nspcvtable")
                emit(options, {0xfa, 6, opt == "nspcvtable"});
            else if (opt == "amk109hotpatch") {
                hotpatch = true;
                emit(options, {0xfa, 0x7f, 1});
            } else if (opt == "tempoimmunity")
                emit(options, {0xf4, 7});
            else if (opt == "dividetempo")
                divisor = number(255, 1);
            else
                error("unknown option " + opt);
        } else if (d == "samples" || d == "instruments" || d == "spc") {
            require('{');
            skip();
            if (d == "samples") declared = true;
            while (!take('}')) {
                if (d == "spc") {
                    require('#');
                    auto key = name();
                    song.tags[key] = quoted();
                } else if (d == "instruments")
                    instrument_definition();
                else if (take('#')) {
                    auto group = name(true);
                    if (!sizes.contains(group)) error("unknown sample group " + group);
                    group_count += sizes.at(group);
                    song.groups.push_back(group);
                } else
                    song.samples.push_back(quoted());
                if (group_count + song.samples.size() > 256) error("too many samples");
                skip();
            }
        } else
            error("unknown directive #" + d);
    }
    int sample() {
        auto file = quoted();
        auto it = std::find(song.samples.begin(), song.samples.end(), file);
        if (it != song.samples.end()) return group_count + (it - song.samples.begin());
        // Instruments can name a BRR already present in a declared sample group.
        // Names compare without case, and "../group/x" beside the #path folder is group/x.
        auto relative = [](string name) {
            std::replace(name.begin(), name.end(), '\\', '/');
            name = std::filesystem::path(name).lexically_normal().generic_string();
            while (name.rfind("../", 0) == 0) name.erase(0, 3);
            return lowercase(name);
        };
        auto beside = [&](const string &name) { return relative(song.path.empty() ? name : song.path + "/" + name); };
        auto name = relative(file), path = beside(file);
        for (size_t i = 0; i < song.samples.size(); ++i)
            if (beside(song.samples[i]) == path) return group_count + i;
        int offset = 0;
        for (const auto &group : song.groups) {
            if (auto found = files.find(group); found != files.end()) {
                const auto &entries = found->second;
                if (entries.size() != size_t(sizes.at(group))) error("sample group size mismatch");
                for (size_t i = 0; i < entries.size(); ++i) {
                    auto entry = relative(entries[i]);
                    if (entry == path || entry == name) return offset + i;
                }
            }
            offset += sizes.at(group);
        }
        error("undeclared sample " + file);
    }
    void instrument_definition() {
        if (instruments.size() >= 226 * 6) error("too many instruments");
        if (take('@'))
            instruments.push_back(stock[number(29)]);
        else if (take('n') || take('N'))
            instruments.push_back(128 | number(31, 0, 16, 2));
        else
            instruments.push_back(sample());
        for (int i = 0; i < 5; ++i)
            instruments.push_back(byte());
    }
    void sequence(Stream &b, bool sub, bool triplet, bool remote, int depth, char close) {
        if (depth > 16) error("nesting limit exceeded");
        skip();
        while (!take(close)) {
            item(b, sub, triplet, remote, depth);
            skip();
        }
    }
    void item(Stream &b, bool sub, bool triplet, bool remote, int depth) {
        if (b.data.size() > 65535) error("channel exceeds ARAM");
        char c = next();
        if (version >= 4) c = lower(c);
        if ((c >= 'a' && c <= 'g') || c == 'r' || c == '^') {
            if (remote || (!selected && version != 0)) error("note outside a channel");
            note(b, c, triplet);
            return;
        }
        switch (c) {
        case 'o':
            ch->octave = number(6, 1);
            break;
        case '<':
        case '>':
            shift(c);
            break;
        case 'h':
            ch->tune = number(127, -128);
            break;
        case 'l':
            if (version >= 4) {
                int ticks = take('=') ? number(65535, 1) : 192 / number(192, 1);
                ch->default_ticks = dotted_ticks(ticks);
            } else
                ch->default_ticks = 192.0 / number(192, 1);
            break;
        case 'v':
        case 'w':
        case 't':
            volume_or_tempo(b, c);
            break;
        case 'q':
            ch->velocity = two_hex(1, 127);
            b.velocity = -1;
            break;
        case 'n':
            emit(b.data, {0xf8, number(31, 0, 16, 2)});
            break;
        case 'p': {
            int rate = number();
            require(',');
            int extent = number(), delay = 0;
            if (take(',')) {
                delay = rate;
                rate = extent;
                extent = number();
            }
            command(b, {0xde, (uint8_t)delay, (uint8_t)rate, (uint8_t)extent});
            break;
        }
        case 'y': {
            int v = number(20);
            if (take(',')) {
                // AMK 1.0.9 accepts 2 and packs the flags into one byte.
                int limit = version >= 4 ? 2 : 1;
                v |= number(limit) << 7;
                require(',');
                v |= number(limit) << 6;
            }
            emit(b.data, {0xdb, v});
            break;
        }
        case '@': {
            int v = number();
            if (v >= 30 && size_t(v - 30) >= instruments.size() / 6) error("undefined instrument");
            ch->instrument = v;
            ch->drum = -1;
            if (v >= 21 && v <= 29)
                ch->drum = v;
            else
                emit(b.data, {0xda, v});
            break;
        }
        case '?':
            if (!digit() || number() == 0) loop = false;
            break;
        case '/':
            if (sub) error("intro inside loop");
            b.intro = b.data.size();
            b.duration = 0;
            break;
        case '$':
            raw(b);
            break;
        case '{':
            if (triplet) error("nested triplets");
            sequence(b, sub, true, remote, depth + 1, '}');
            break;
        case '[':
            if (take('[')) {
                emit(b.data, {0xe6, 0});
                b.forget();
                sequence(b, sub, triplet, remote, depth + 1, ']');
                require(']');
                emit(b.data, {0xe6, number(255, 1) - 1});
                b.forget();
            } else {
                if (sub) error("nested loop");
                subroutine(-1, triplet, false);
                call(b, last);
            }
            break;
        case '(':
            parenthesis(b, sub, triplet);
            break;
        case '*':
            if (sub || last < 0) error("no loop to recall");
            call(b, last);
            break;
        default:
            // AddmusicK 1.0.5 rejects stray accents, but songs made for later versions have them.
            if (version >= 4 && static_cast<unsigned char>(c) >= 0x80) break;
            auto start = pos - 1;
            if (static_cast<unsigned char>(c) >= 0xc0)
                while ((static_cast<unsigned char>(peek()) & 0xc0) == 0x80)
                    next();
            error("unexpected character '" + string(s.substr(start, pos - start)) + "'");
        }
    }
    void volume_or_tempo(Stream &b, char c) {
        uint8_t op = c == 't' ? 0xe2 : c == 'v' ? 0xe7 : 0xe0;
        uint8_t value = number();
        if (version >= 3) {
            skip();
            if (take(',')) {
                skip();
                command(b, {uint8_t(op + 1), value, uint8_t(number())});
                return;
            }
        }
        command(b, {op, value});
    }
    void subroutine(int key, bool triplet, bool remote) {
        auto inst = ch->instrument, drum = ch->drum;
        int id = subs.size();
        if (id >= 16384) error("too many loops");
        subs.emplace_back(); // keeps the id: old gain commands in the body add subroutines of their own
        Stream body;
        // Loops in #am4 and #amm songs share a transposition of their own.
        if (!version) std::swap(ch->tune, loop_tune);
        sequence(body, true, triplet, remote, 1, ']');
        if (!version) std::swap(ch->tune, loop_tune);
        subs[id] = std::move(body);
        ch->instrument = inst;
        ch->drum = drum;
        if (key >= 0 && !labels.emplace(key, id).second) error("duplicate label");
        if (!remote) last = id;
    }
    void call(Stream &b, int id) {
        b.data.push_back(0xe9);
        b.pointer(id);
        b.data.push_back(digit() ? number(255, 1) : 1);
        b.forget();
    }
    void parenthesis(Stream &b, bool sub, bool triplet) {
        skip();
        if (peek() == '"') {
            int index = sample();
            skip();
            require(',');
            emit(b.data, {0xf3, index, byte()});
            skip();
            require(')');
            return;
        }
        bool remote = take('!');
        if (remote && version >= 3 && take('!')) {
            skip();
            int type = number(4, -1);
            skip();
            require(')');
            emit(b.data, {0xfc, 0, 0, type == 0 ? 0 : type == -1 ? 8 : 7, 0});
            return;
        }
        int key = number(65535);
        skip();
        if (remote) {
            require(',');
            skip();
            int type = number(8, -1);
            if (type == 5 || type == 6) error("reserved remote event");
            skip();
            int arg = 0;
            if (take(',')) {
                skip();
                arg = peek() == '$' ? byte() : rounded(length(triplet));
                skip();
            } else if (type == 1 || type == 2)
                error("timed remote event requires a delay");
            if (arg > 256) error("remote argument exceeds 256 ticks");
            require(')');
            b.data.push_back(0xfc);
            if (type == 0 || type == 7 || type == 8)
                emit(b.data, {0, 0});
            else if (labels.contains(65536 + key))
                b.pointer(labels.at(65536 + key));
            else
                error("undefined remote code");
            emit(b.data, {type, arg});
            return;
        }
        require(')');
        if (sub) error("nested loop call");
        if (s.substr(pos, 2) != "[[" && take('[')) subroutine(key, triplet, false);
        if (!labels.contains(key)) error("undefined loop label");
        call(b, labels.at(key));
    }
    int two_hex(int min, int max) {
        auto from = pos;
        int value = number(max, min, 16, 2);
        if (pos - from != 2) error("expected two hex digits");
        return value;
    }
    void shift(char c) {
        ch->octave += c == '<' ? -1 : 1;
        // Transposition can still bring a shifted octave into the playable range.
        if (ch->octave < -1 || ch->octave > 7) error("octave out of range");
    }
    int pitch(char c) {
        if (c < 'a' || c > 'g') error("expected pitch");
        int offset = 0;
        switch (ch->instrument) {
        case 2:
            offset = -5;
            break;
        case 9:
        case 12:
            offset = 5;
            break;
        case 10:
            offset = -6;
            break;
        case 15:
            offset = -8;
            break;
        }
        int acc = take('+') ? 1 : take('-') ? -1 : 0;
        int n = 128 + 12 * (ch->octave - 1) + int(string_view("c d ef g a b").find(c)) + acc +
                ch->tune.value_or(offset);
        if (n < 128 || n > 197) error("pitch out of range");
        return n;
    }
    int dotted_ticks(int ticks) {
        int total = ticks;
        while (take('.'))
            total += (ticks /= 2);
        return total;
    }
    double length(bool triplet) {
        double n = ch->default_ticks;
        if (take('='))
            n = number(65535);
        else if (digit())
            n = 192.0 / number(65535, 1);
        if (version >= 4) {
            int ticks = dotted_ticks(int(n));
            return triplet ? std::round(ticks * 2.0 / 3) : ticks;
        }
        double extra = n;
        while (take('.'))
            n += (extra *= 0.5);
        return triplet ? n * 2 / 3 : n;
    }
    int rounded(double n) {
        if (n > 8300000) error("duration too long");
        return int(n / divisor + 0.5);
    }
    void note(Stream &b, char c, bool triplet) {
        int code = c == 'r' ? 199 : c == '^' ? 198 : pitch(c);
        if (code < 198 && ch->drum >= 0) {
            code = 187 + ch->drum;
            // In #amk songs, the last two channels repeat a drum until the next instrument.
            if (version < 1 || ch < &channels[6]) ch->drum = -1;
        }
        double total = length(triplet), tail = 0;
        bool bend = false, joined = false;
        while (true) {
            if (version >= 4) skip();
            bend = c == '^' && peek() == '$' && s.size() - pos >= 3 && lower(s[pos + 1]) == 'd' &&
                   lower(s[pos + 2]) == 'd';
            skip();
            if (peek() != '^' && !(code == 199 && lower(peek()) == 'r')) break;
            c = lower(next());
            tail = length(triplet);
            total += tail;
            joined = true;
        }
        bool slide = take('&');
        if ((slide || bend) && joined) {
            group(b, code, rounded(total - tail), false);
            code = code == 199 ? 199 : 198;
            total = tail;
        }
        group(b, code, rounded(total), slide || bend);
        if (slide) b.slide = true;
    }
    void group(Stream &b, int code, int ticks, bool bend) {
        if (!ticks) return;
        notes = true;
        if (b.slide) {
            emit(b.data, {0xdd, 0, b.duration, code});
            b.slide = false;
        }
        // A bend uses the last duration, so put a short remainder first.
        int part = std::min(127, ticks);
        if (bend && ticks % 127)
            part = ticks % 127;
        else if (!bend && ticks > 127 && ticks <= 254 && ticks % 2 == 0)
            part = ticks / 2;
        while (ticks) {
            if (part != b.duration || b.velocity != ch->velocity) b.data.push_back(part);
            if (b.velocity != ch->velocity) b.data.push_back(ch->velocity);
            b.duration = part;
            b.velocity = ch->velocity;
            b.data.push_back(code);
            if (code != 199) code = 198;
            ticks -= part;
            part = std::min(ticks, 127);
        }
    }

    void raw(Stream &b) {
        constexpr int count[] = {1, 1, 2, 3, 3, 0, 1, 2, 1, 2, 1,  3, 1, 1, 2, 3, 1, 3, 3,
                                 2, 1, 3, 0, 3, 3, 2, 1, 8, 2, -1, 1, 2, 2, 2, 4, 0, 0};
        int op = hex();
        if (op < 128 && version == 0) return;
        if (op < 0xda || op > 0xfe || op == 0xf7) error("unknown hex command");
        Bytes v{(uint8_t)op};
        for (int i = 0, n = version == 1 && op == 0xfc ? 2 : count[op - 0xda]; i < n; ++i) {
            skip();
            if (op == 0xdd && i == 2 && peek() != '$') {
                while (peek() == '<' || peek() == '>' || lower(peek()) == 'o') {
                    char c = next();
                    if (lower(c) == 'o')
                        ch->octave = number(6, 1);
                    else
                        shift(c);
                    skip();
                }
                v.push_back(pitch(lower(next())));
                length(false); // AddmusicK reads a length here and ignores it.
            } else
                v.push_back(byte());
            if (op == 0xfb && i == 0) {
                if (v[1] > 0x81) error("unknown arpeggio mode");
                n = v[1] < 128 ? v[1] + 2 : 3;
            }
        }
        if (version == 1 && (op == 0xfc || (op == 0xfa && v[1] == 5))) {
            old_gain(b, op == 0xfa, v[1], v[2]);
            return;
        }
        if (op == 0xfa && v[1] == 0xfe) {
            // Bit 7 continues the mask. Only bit 0 of the second byte is defined.
            if (v.back() & 0x80) {
                int extension = byte();
                if (extension > 1) error("unknown hotpatch extension");
                v.push_back(extension);
            }
        }
        if (op == 0xfc && (v[3] == 5 || v[3] == 6 || (v[3] > 8 && v[3] != 255)))
            error("unknown remote event");
        if (am4 && op == 0xed && v[1] >= 128) {
            int last_byte = byte();
            if (v[1] == 0x81)
                emit(b.data, {0xfa, 2, v[2]});
            else if (v[1] != 0x80)
                error("unsupported AM4 memory operation");
            else if (v[2] != 0x6d && v[2] != 0x7d)
                emit(b.data, {0xf6, v[2], last_byte});
            return;
        }
        command(b, std::move(v));
    }
    // #amk 1 has $FC ticks gain (before a note ends) and $FA $05 gain (at its release).
    // Both become remote code, with the instrument's envelope restored at key-on.
    void old_gain(Stream &b, bool release, int ticks, int gain) {
        if (release)
            ch->old_release = gain != 0;
        else
            ch->old_gain = ticks;
        if (!gain && (release || (!ch->old_gain && !ch->old_release))) {
            ch->old_gain = 0;
            emit(b.data, {0xfc, 0, 0, 0, 0});
            return;
        }
        auto code = [&](int key, Bytes bytes) {
            auto [it, fresh] = gain_code.emplace(key, int(subs.size()));
            if (fresh) subs.emplace_back().data = std::move(bytes);
            b.data.push_back(0xfc);
            b.pointer(it->second);
        };
        code(-1, {0xf4, 9});
        emit(b.data, {255, 0});
        code(gain, {0xfa, 1, uint8_t(gain)});
        // With both on, the last gain given comes at the release.
        bool before = ch->old_gain && !ch->old_release;
        emit(b.data, {before ? 2 : 3, before ? ch->old_gain : 0});
    }
    void command(Stream &b, Bytes v) {
        // Raw DSP writes can change the echo address or re-enable writes.
        if (v[0] == 0xef || v[0] == 0xf1 || v[0] == 0xf2 || v[0] == 0xf5 || v[0] == 0xf6 ||
            (v[0] == 0xf4 && v[1] == 3) || (v[0] == 0xfa && v[1] == 4 && v[2] != 0x80))
            uses_echo = true;
        switch (v[0]) {
        case 0xda:
            ch->instrument = v[1];
            ch->drum = -1;
            break;
        case 0xe6:
        case 0xe9:
            b.forget();
            break;
        case 0xef:
            std::rotate(v.begin() + 1, v.begin() + 2, v.end());
            break;
        case 0xf4:
            if (v[1] == 4 || v[1] > 9) error("unknown $F4 command");
            break;
        case 0xf6:
            if (v[1] == 0x7d) song.echo = std::max(song.echo, v[2] & 15);
            break;
        case 0xfa:
            if (v[1] == 0xfe || (v[1] == 0x7f && v[2] <= 7)) break;
            if (v[1] == 4 && v[2] == 0x80) break;
            if (v[1] == 5 || v[1] > 6) error("unknown $FA command");
            if (v[1] != 4) break;
            [[fallthrough]];
        case 0xf1: {
            int delay = v[v[0] == 0xfa ? 2 : 1];
            if (delay > 15) error("echo delay exceeds 15");
            song.echo = std::max(song.echo, delay);
            break;
        }
        case 0xdd:
        case 0xe3:
        case 0xeb:
        case 0xec:
            v[2] /= divisor;
            [[fallthrough]];
        case 0xdc:
        case 0xe1:
        case 0xe8:
        case 0xea:
        case 0xf2:
        case 0xe2:
            v[1] /= divisor;
            break;
        case 0xde:
        case 0xe5:
            v[1] /= divisor;
            v[2] = std::min(255, v[2] * divisor);
            break;
        case 0xfb:
            v[2] /= divisor;
            break;
        }
        if ((v[0] == 0xe2 && !v[1]) || (v[0] == 0xe3 && !v[2])) error("zero tempo");
        append(b.data, v);
    }
    void pointer(int at, int target) {
        if (target > 65535) error("song exceeds ARAM");
        put(song.bytes, at, target);
        song.relocations.push_back(at);
    }
    Song finish() {
        int first = -1;
        bool intro = false;
        for (int i = 0; i < 8; ++i) {
            auto &c = channels[i];
            if (first < 0 && (!c.main.data.empty() || (i == 0 && c.started))) first = i;
            intro |= c.main.intro >= 0;
        }
        if (first < 0) error("no playable channel");
        // A manual preset/mask must be the first command to protect the last ARAM page.
        const auto &start = channels[first].main.data;
        bool dry_start = start.size() >= 3 && start[0] == 0xfa &&
                         ((start[1] == 0x7f && start[2] == 1) || (start[1] == 0xfe && (start[2] & 0x20)));
        song.echo_disabled = (hotpatch || dry_start) && !uses_echo;
        auto &out = song.bytes;
        song.instruments = 4 + 2 * intro + 2 * loop;
        out.resize(song.instruments);
        append(out, instruments);
        int table = out.size();
        pointer(0, table);
        if (intro) pointer(2, table + 16);
        if (loop) {
            out[song.instruments - 4] = 255;
            pointer(song.instruments - 2, 2 * intro);
        }
        out.resize(table + (intro ? 32 : 16));
        vector<std::pair<int, int>> fixups;
        auto write = [&](const Stream &stream) {
            for (auto [at, id] : stream.calls)
                fixups.emplace_back(out.size() + at, id);
            append(out, stream.data);
            out.push_back(0);
        };
        // A channel containing only options would end the entire phrase immediately.
        int option_channel = version >= 3 ? first : 0;
        for (int i = 0; i < 8; ++i) {
            auto &stream = channels[i].main;
            if (stream.data.empty() && i != first && (i != option_channel || options.empty())) continue;
            pointer(table + i * 2, out.size());
            if (i == first) {
                if (hotpatch) {
                    emit(out, {0xfa, 4, song.echo_disabled ? 0x80 : song.echo});
                    emit(out, {0xfa, 6, 1});
                } else {
                    if (version >= 2) emit(out, {0xf4, 8});
                    emit(out, {0xfa, 4, song.echo_disabled ? 0x80 : 0});
                }
                if (louder) emit(out, {0xf4, 8});
            }
            if (i == option_channel) append(out, options);
            if (intro)
                pointer(table + 16 + i * 2,
                        stream.intro < 0 ? word(out, table + i * 2) : int(out.size()) + stream.intro);
            write(stream);
        }
        vector<int> addresses;
        for (auto &s : subs) {
            addresses.push_back(out.size());
            write(s);
        }
        if (out.size() > 65535) error("song exceeds ARAM");
        for (auto [at, id] : fixups)
            pointer(at, addresses.at(id));
        if (out.size() < size_t(pad)) out.resize(pad);
        return std::move(song);
    }
};
} // namespace
Song compile(string_view source, const GroupSizes &sizes) {
    return compile(source, sizes, {});
}
Song compile(string_view source, const GroupSizes &sizes, const GroupFiles &files) {
    auto input = preprocess(source);
    return Parser(input, sizes, files).run();
}
} // namespace pulsar
