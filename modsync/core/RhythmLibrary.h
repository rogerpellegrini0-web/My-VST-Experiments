#pragma once

// Rhythm patterns for the Rhythm output (Apollo out 3 -> 568 SHIFT IN 3). With every step of
// the 568 row switched on, the voice on that row plays exactly the hits of the pattern.
//
// A pattern is a string of cells on a fixed grid, `grid` cells per beat (quarter note):
//   4 = 16th notes, 2 = 8th notes, 3 = 8th-note triplets, 6 = 16th-note triplets, 1 = quarters
//   'x' = one trigger, '.' = rest, '2' '3' '4' = a ratchet of that many triggers in the cell.
// The pattern repeats; its length need not match the bar (that is how polymeters work).

#include <string>
#include <vector>

namespace modsync
{

struct RhythmPattern
{
    std::string name;
    std::string group;      // menu heading
    int         grid = 4;   // cells per beat
    std::string hits;
    bool        mutate = false;   // flip two cells every two bars (deterministic)
    std::string meter;      // the time signature it belongs in, for the menu and manual
};

// Index 0 of the Rhythm parameter is "Off" (the clock itself); index i > 0 is
// rhythmLibrary()[i - 1].
const std::vector<RhythmPattern>& rhythmLibrary();

// A groove template: a timing feel for the clock. Each position of a short cycle (on a
// grid of `grid` positions per beat, counted from bar 1) is moved by `offsets[i]` cells
// (+ = later). Steps between grid positions move by the interpolated amount, so the
// template works at any Clock Resolution. Position 0 of every cycle stays put.
struct GrooveTemplate
{
    std::string name;
    int         grid = 4;
    std::vector<double> offsets;
    std::string meter;      // the time signature it is meant for
    std::string feel;       // one line for the manual / tooltip
};

// Index 0 of the Groove parameter is "None"; index i > 0 is grooveLibrary()[i - 1].
const std::vector<GrooveTemplate>& grooveLibrary();

// A Euclidean rhythm: k hits spread as evenly as possible over n cells, starting on a hit.
std::string euclid (int k, int n);

} // namespace modsync
