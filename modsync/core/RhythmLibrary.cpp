#include "RhythmLibrary.h"

namespace modsync
{

std::string euclid (int k, int n)
{
    // Bjorklund's algorithm (as in Toussaint's "The Euclidean Algorithm Generates
    // Traditional Musical Rhythms"): E(3,8) = tresillo, E(5,8) = cinquillo.
    if (n <= 0)
        return {};
    k = k < 0 ? 0 : (k > n ? n : k);
    std::vector<std::string> a ((size_t) k, "x"), b ((size_t) (n - k), ".");
    while (b.size() > 1)
    {
        const size_t m = a.size() < b.size() ? a.size() : b.size();
        std::vector<std::string> na, nb;
        for (size_t i = 0; i < m; ++i)
            na.push_back (a[i] + b[i]);
        for (size_t i = m; i < a.size(); ++i) nb.push_back (a[i]);
        for (size_t i = m; i < b.size(); ++i) nb.push_back (b[i]);
        a = std::move (na);
        b = std::move (nb);
        if (m == 0)
            break;
    }
    std::string s;
    for (auto& x : a) s += x;
    for (auto& x : b) s += x;
    return s;
}

const std::vector<RhythmPattern>& rhythmLibrary()
{
    static const std::vector<RhythmPattern> lib = []
    {
        std::vector<RhythmPattern> v;
        auto add = [&v] (const char* group, const char* name, int grid, std::string hits,
                         const char* meter, bool mutate = false)
        {
            v.push_back ({ name, group, grid, std::move (hits), mutate, meter });
        };

        // ---- Basics: subdivisions and the plainest accompaniment figures ----
        const char* B = "Basic";
        add (B, "Quarters",                 1, "x",                 "any");
        add (B, "8ths",                     2, "x",                 "any");
        add (B, "16ths",                    4, "x",                 "any");
        add (B, "Offbeat 8ths",             2, ".x",                "any");
        add (B, "8th triplets",             3, "x",                 "any");
        add (B, "Dotted 8ths (3 vs 4)",     4, "x..",               "any");
        add (B, "Silent",                   1, ".",                 "any");

        // ---- Latin American ----
        const char* L = "Latin";
        add (L, "Son clave 3-2",            4, "x..x..x...x.x...",  "4/4");
        add (L, "Son clave 2-3",            4, "..x.x...x..x..x.",  "4/4");
        add (L, "Rumba clave 3-2",          4, "x..x...x..x.x...",  "4/4");
        add (L, "Rumba clave 2-3",          4, "..x.x...x..x...x",  "4/4");
        add (L, "Bossa nova clave",         4, "x..x..x...x..x..",  "4/4");
        add (L, "Samba (teleco-teco)",      4, "x.x..x.x.x..x.x.",  "2/4");
        add (L, "Baiao",                    4, "x..x....",          "2/4");
        add (L, "Tresillo",                 4, "x..x..x.",          "2/4");
        add (L, "Cinquillo",                4, "x.xx.xx.",          "2/4");
        add (L, "Habanera",                 4, "x..xx.x.",          "2/4");
        add (L, "Tango 3-3-2",              2, "x..x..x.",          "4/4");
        add (L, "Tango marcato",            1, "x",                 "4/4");
        add (L, "6/8 bell (12/8)",          3, "x.x.xx.x.x.x",      "12/8");

        // ---- European dances ----
        const char* D = "Dances";
        add (D, "Waltz (pah-pah)",          1, ".xx",               "3/4");
        add (D, "Minuet",                   2, "x.xxx.",            "3/4");
        add (D, "Sarabande",                2, "x.x..x",            "3/4");
        add (D, "Polonaise",                4, "x.xxx.x.x.x.",      "3/4");
        add (D, "Mazurka",                  4, "x..xx...x...",      "3/4");
        add (D, "Siciliana",                4, "x..xx.x..xx.",      "6/8");
        add (D, "Gigue / jig",              2, "x.xx.x",            "6/8");
        add (D, "Tarantella",               2, "xxxxxx",            "6/8");
        add (D, "March (2/4)",              4, "x...x.x.",          "2/4");

        // ---- Indian talas: the claps (tali) of each vibhag on the matras; the
        //      khali (wave) vibhags stay silent. One matra = one cell. ----
        const char* T = "Indian tala";
        add (T, "Teentaal (16: 4+4+4+4)",   1, "x...x.......x...",  "16 matras");
        add (T, "Jhaptaal (10: 2+3+2+3)",   1, "x.x....x..",        "10 matras");
        add (T, "Ektaal (12: 2+2+2+2+2+2)", 1, "x...x...x.x.",      "12 matras");
        add (T, "Rupak (7: 3+2+2)",         1, "...x.x.",           "7 matras");
        add (T, "Dadra (6: 3+3)",           1, "x.....",            "6 matras");
        add (T, "Keherwa (8: 4+4)",         1, "x.......",          "8 matras");

        // ---- Berlin School: sequencer devices of the 1970s electronic records ----
        const char* S = "Berlin School";
        add (S, "Gallop",                   4, "x.xx",              "4/4");
        add (S, "Reverse gallop",           4, "xx.x",              "4/4");
        add (S, "Driving 16ths, gap on 4",  4, "xxx.",              "4/4");
        add (S, "Phase 13",                 4, "xx.xxx.xx.xxx",     "4/4");
        add (S, "Phase 15",                 4, "xxx.xx.xxx.xx.x",   "4/4");
        add (S, "Phase 7",                  4, "xx.xx.x",           "4/4");
        add (S, "Ratchet on each beat",     4, "2xxx",              "4/4");
        add (S, "Ratchet turnaround",       4, "xxxxxxxxxxxx2x34",  "4/4");
        add (S, "32nds (double-time)",      4, "2",                 "4/4");
        add (S, "Mutating 16ths",           4, "xx.xxx.xx.xxx.x.",  "4/4", true);
        add (S, "Mutating gallop",          4, "x.xxx.xxx.xxx.xx",  "4/4", true);

        // ---- Euclidean (k hits over n cells, as evenly as possible) ----
        const char* E = "Euclidean";
        const int pairs[][3] = { { 3, 8, 4 }, { 5, 8, 4 }, { 5, 12, 4 }, { 7, 12, 4 },
                                 { 5, 16, 4 }, { 7, 16, 4 }, { 9, 16, 4 }, { 11, 16, 4 },
                                 { 4, 9, 4 }, { 5, 9, 4 }, { 7, 13, 4 } };
        for (auto& p : pairs)
            add (E, ("E(" + std::to_string (p[0]) + "," + std::to_string (p[1]) + ")").c_str(),
                 p[2], euclid (p[0], p[1]), "any");
        return v;
    }();
    return lib;
}

} // namespace modsync
