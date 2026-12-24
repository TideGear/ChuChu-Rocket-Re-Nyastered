// Names without offensive words. There is no chat: the names of players and rooms are the only text strangers see. The server cleans what it passes on, and each game cleans what it shows, so
// that a server which does not play along changes nothing. It looks through capitals, digits for letters (sh1t), doubled letters, separators and letters set apart; no filter finds everything.
#pragma once
#include "net_word_list.hpp"
#include <string>
#include <vector>
namespace ccr { namespace net {

class NameFilter {
public:
    std::vector<std::string> extra;                     // the server owner's own words, whole words like kBadWords
    void add(const std::string& line) { std::string w; for (char c : line) if (alnum(c)) w += lower(c); if (w.size() > 1) extra.push_back(w); }
    bool bad(const std::string& name) const {
        std::vector<std::string> words(1); std::string all; char before = 0;
        for (char c : name) {                           // words end at anything but a letter or digit (signs that stand for letters count as those), and before a capital: BigCat
            const bool letter = alnum(c) || sign(c); if (!letter || (upper(c) && before >= 'a' && before <= 'z')) { if (!words.back().empty()) words.emplace_back(); }
            if (letter) { words.back() += lower(c); all += lower(c); } before = c;
        }
        std::vector<std::string> tries = words; std::string apart;   // f u c k: letters on their own are read together
        for (const std::string& w : words) { if (w.size() == 1) apart += w; else { if (apart.size() > 2) tries.push_back(apart); apart.clear(); } } if (apart.size() > 2) tries.push_back(apart);
        std::string run; for (char c : name) { if (c == ' ') { if (!run.empty()) tries.push_back(run); run.clear(); } else if (alnum(c) || sign(c)) run += lower(c); } if (!run.empty()) tries.push_back(run);   // and BIGcat or big_cat as one word too
        for (const std::string& w : tries) for (const std::string& r : readings(w)) if (word(r)) return true;
        for (const std::string& r : readings(all)) for (const char* const* b = kBadAnywhere; *b; ++b) if (r.find(*b) != std::string::npos) return true;
        for (size_t i = 0; i < words.size(); ++i) { std::string two = words[i]; for (size_t k = i + 1; k < words.size() && k < i + 5; ++k) { two += words[k]; for (const std::string& r : readings(two)) if (listed(kBadWords, r) && r.size() > 6) return true; } }   // entries of several words
        return false;
    }
    std::string clean(const std::string& name, const char* instead) const { return bad(name) ? instead : name; }
private:
    static bool upper(char c) { return c >= 'A' && c <= 'Z'; }
    static bool alnum(char c) { return upper(c) || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); }
    static bool sign(char c) { return c == '@' || c == '$' || c == '!' || c == '|' || c == '+'; }
    static char lower(char c) { return upper(c) ? (char)(c + 32) : c; }
    static bool listed(const char* const* list, const std::string& w) { for (; *list; ++list) if (w == *list) return true; return false; }
    bool word(const std::string& w) const {
        if (listed(kFineWords, w)) return false; if (listed(kBadWords, w)) return true; for (const std::string& e : extra) if (w == e) return true;
        for (const char* const* b = kBadInside; *b; ++b) if (w.find(*b) != std::string::npos) return true; return false;
    }
    static std::vector<std::string> readings(const std::string& w) {   // the word with its digits read as letters (1 as i or l) or left out, and with long runs of one letter shortened
        std::vector<std::string> out; auto put = [&](const std::string& s) { if (s.empty()) return; for (const std::string& o : out) if (o == s) return; out.push_back(s); };
        for (int way = 0; way < 3; ++way) {
            std::string s; for (char c : w) { char m = c; switch (c) { case '0': m = 'o'; break; case '1': case '!': case '|': m = way == 1 ? 'l' : 'i'; break; case '3': m = 'e'; break; case '4': case '@': m = 'a'; break; case '5': case '$': m = 's'; break; case '6': case '9': m = 'g'; break; case '7': case '+': m = 't'; break; case '8': m = 'b'; break; default: break; } if (way == 2 && m != c) continue; s += m; }
            put(s); for (size_t keep = 1; keep < 3; ++keep) { std::string t; for (size_t i = 0; i < s.size();) { size_t n = 1; while (i + n < s.size() && s[i + n] == s[i]) ++n; t.append(n > 2 ? keep : n, s[i]); i += n; } put(t); }
        }
        return out;
    }
};
} } // namespace ccr::net
