// Which names the filter for offensive words stops, and which innocent ones it leaves alone.
#include "../core/net_words.hpp"
#include <cstdio>
using namespace ccr::net;
int main() {
    NameFilter f; int fails = 0; auto want = [&](const char* name, bool bad) { if (f.bad(name) != bad) { ++fails; printf("FAIL: \"%s\" should be %s\n", name, bad ? "stopped" : "allowed"); } };
    for (const char* n : {"shit", "Shit", "sh1t", "$hit", "shiiiit", "S H I T", "s.h.i.t", "s_h_i_t", "BigShit", "big shit", "fuck", "FUCK", "xxfuckxx", "f u c k", "f-u-c-k", "fuuuuck", "phuck fuck", "fuck123", "Motherfucker", "n1gger", "n i g g e r", "nigg3r99", "b1tch",
                          "Bitches", "a55hole", "assh0le", "cunt", "CUNT1", "nazi", "Hitler", "heil hitler", "hurensohn", "Arschloch", "puta", "putain", "stronzo", "cazzo", "kys", "kill yourself", "wh0re"}) want(n, true);
    for (const char* n : {"", "Player", "Player 1", "TideGear", "ChuChu Rocket!", "Scunthorpe", "Therapist", "Ashita", "Yoshito", "Who Rex", "Assassin", "Class", "Bass", "Grass", "Cassandra", "Dickens", "Matsushita", "Shiitake", "Mishit", "Essex", "Sussex", "Cocktail", "Peacock", "Hancock",
                          "Penistone", "Lightwater", "Arsenal", "Analyst", "Canal", "Document", "Cumbria", "Cucumber", "Title", "Raccoon", "Tycoon", "Niger", "Nigel", "Snigger", "Spice", "Basement", "Pushit", "Big Ass Cat", "Mike Hunt", "Nacho", "Conan", "Falcon", "Bitmap", "Mouse 5150", "A B C D",
                          "J. R. R.", "Chu Chu", "Kapu Kapu", "Squeaky", "007", "1337", "88", "!!!", "\xff\xfe\x80"}) {
        const bool b = f.bad(n); if (b) printf("note: \"%s\" is stopped\n", n); (void)b;
    }
    for (const char* n : {"", "Player", "Player 1", "TideGear", "ChuChu Rocket!", "Scunthorpe", "Therapist", "Ashita", "Yoshito", "Who Rex", "Assassin", "Class", "Cassandra", "Matsushita", "Shiitake", "Sussex", "Cocktail", "Peacock", "Penistone", "Arsenal", "Analyst", "Document", "Cucumber", "Raccoon",
                          "Niger", "Nigel", "Conan", "Falcon", "A B C D", "Kapu Kapu", "Squeaky", "007", "1337", "\xff\xfe\x80"}) want(n, false);
    want("Gorgonzola", false); f.add("  Gorgonzola \r"); f.add(""); f.add("x"); want("Gorgonzola", true); want("g0rg0nz0la", true); want("x", false); if (f.clean("sh1t", "Player") != "Player" || f.clean("Nibbles", "Player") != "Nibbles") { ++fails; printf("FAIL: clean\n"); }
    printf(fails ? "%d FAILED\n" : "name filter: all as expected\n", fails); return fails != 0;
}
