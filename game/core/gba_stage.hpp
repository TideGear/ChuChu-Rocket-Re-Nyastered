// Stage creation of the GBA game: the board being made, its tools and rules. From the ROM: editor loop 0x08010FF8, File 0x08013308, Play 0x0801343C, Walls 0x08013708, Mice 0x08013B48, Cats 0x08013C08,
// Solution 0x08013CC8, Hatch 0x08013D7C, Rockets 0x08013E30 (4P), 0x0801405C (Team), 0x08014128 (Cat soccer), 0x08013FC4 (the others), Pits 0x080141F4, counting 0x08012574, saving 0x0801F794.
#pragma once
#include "sim.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace ccr {
struct GbaStage {
    enum Kind { FourPlayer, Team, GetMice, RunAway, LunchTime, HundredMice, CatSoccer, Puzzle, Kinds };   // byte 0x03002F78
    enum Tool { File, Play, Walls, Mice, Cats, Solution, Rockets, Hatch, Pits, Tools };
    enum Button { BtnA, BtnB, BtnL, BtnR };
    enum Message { None = -1, MiceFull, CatsFull, ArrowsFull, HatchesFull, BlueFull, RedFull, YellowFull, GreenFull, GoalsFull, TeamAFull, TeamBFull, SoccerAFull, SoccerBFull, NoMouse, NotSolved, NoFiles, NeedFour, NeedTeam, NeedSoccer, NeedHatch, AskNew, Messages };   // the numbers of 0x080126AC
    // A cell as in the ROM (0x03002FA0): walls, one object with its direction (0 right, 1 down, 2 left, 3 up) or owner, and an arrow of the solution.
    enum : uint16_t { WallN = 0x8000, WallW = 0x4000, WallS = 0x2000, WallE = 0x1000, Cat = 0x200, Mouse = 0x100, Pit = 0x80, Arrow = 0x40, Rocket = 0x20, Gate = 0x10 };
    static constexpr int kCells = kCols * kRows, kNameLength = 20, kMice = 100, kCats = 20, kArrows = 12, kGates = 4, kGoals = 30;
    static constexpr size_t kSerializedBytes = 8 + 2 * kCells + kNameLength;

    std::array<uint16_t, kCells> cells{};
    std::string name;

    static int slots(int kind) { return kind >= GetMice && kind <= CatSoccer ? 5 : 25; }
    static bool named(int kind) { return kind >= GetMice; }   // 4P and Team boards are saved without a comment
    static std::vector<int> tools(int kind) {
        switch (kind) {
        case GetMice: return {File, Play, Walls, Mice, Rockets, Pits};
        case RunAway: return {File, Play, Walls, Mice, Cats, Rockets, Pits};
        case LunchTime: return {File, Play, Walls, Mice, Cats, Pits};
        case Puzzle: return {File, Play, Walls, Mice, Cats, Solution, Rockets, Pits};
        default: return {File, Play, Walls, Rockets, Hatch, Pits};
        }
    }
    uint16_t& at(int x, int y) { return cells[(size_t)(y * kCols + x)]; }
    uint16_t at(int x, int y) const { return cells[(size_t)(y * kCols + x)]; }
    int count(uint16_t mask, uint16_t is) const { return (int)std::count_if(cells.begin(), cells.end(), [&](uint16_t c) { return (c & mask) == is; }); }
    int mice() const { return count(Mouse, Mouse); }
    int rockets(int owner) const { return count(Rocket | 3, (uint16_t)(Rocket | owner)); }

    static uint16_t wallOf(int button) { static constexpr uint16_t of[4] = {WallN, WallS, WallW, WallE}; return of[button & 3]; }
    bool wall(int x, int y, int button) const { return (at(x, y) & wallOf(button)) != 0; }
    void setWall(int x, int y, int button, bool on) {   // on both sides of the edge; at the rim the other side is across the board
        static constexpr int dx[4] = {0, 0, -1, 1}, dy[4] = {-1, 1, 0, 0}, back[4] = {BtnB, BtnA, BtnR, BtnL};
        uint16_t &here = at(x, y), &there = at((x + dx[button] + kCols) % kCols, (y + dy[button] + kRows) % kRows); const uint16_t a = wallOf(button), b = wallOf(back[button]);
        if (on) { here |= a; there |= b; } else { here = (uint16_t)(here & ~a); there = (uint16_t)(there & ~b); }
    }
    static int facing(int button) { static constexpr int of[4] = {3, 1, 2, 0}; return of[button & 3]; }   // A up, B down, L left, R right

    struct Result { int message = None; bool set = false, changed = false; };   // set: something was put there (sound 5), otherwise taken away (sound 6)
    Result use(int kind, int tool, int button, int x, int y) {
        uint16_t& c = at(x, y); Result r;
        auto change = [&](uint16_t keep, uint16_t same, uint16_t what) { r.changed = true; r.set = (c & same) != what; c = (uint16_t)((c & keep) | (r.set ? what : 0)); };
        auto object = [&](uint16_t what) { change(0xfc0c, 0x3f3, what); };   // 0x080135D4
        auto remove = [&](uint16_t what) { if ((c & 0x3f3) == what) { c &= 0xfc0c; r.changed = true; } };   // 0x08013640
        switch (tool) {
        case Mice: case Cats: {
            const uint16_t kindBit = tool == Mice ? Mouse : Cat;
            if (count(kindBit, kindBit) >= (tool == Mice ? kMice : kCats) && !(c & kindBit)) { r.message = tool == Mice ? MiceFull : CatsFull; return r; }
            change(0xfc4c, 0x3b3, (uint16_t)(kindBit | facing(button))); return r; }   // 0x08013568
        case Solution: {
            if (count(Arrow, Arrow) >= kArrows && !(c & Arrow)) { r.message = ArrowsFull; return r; }
            change(0xff03, 0x4c, (uint16_t)(Arrow | facing(button) << 2)); return r; }   // 0x080136A0
        case Hatch:
            if (count(Gate, Gate) >= kGates && !(c & Gate)) { r.message = HatchesFull; return r; }
            object((uint16_t)(Gate | facing(button))); return r;
        case Rockets: {
            if (kind == FourPlayer) {
                static constexpr int owner[4] = {0, 2, 1, 3}, full[4] = {BlueFull, YellowFull, RedFull, GreenFull}; const uint16_t what = (uint16_t)(Rocket | owner[button]);
                if (rockets(owner[button]) && (c & 0x23) != what) { r.message = full[owner[button]]; return r; }
                object(what); return r;
            }
            if (button > BtnB) return r;
            if (kind == Team || kind == CatSoccer) {
                const uint16_t what = (uint16_t)(Rocket | button);
                if (rockets(button) >= 2 && (c & 0x23) != what) { r.message = (kind == Team ? TeamAFull : SoccerAFull) + button; return r; }
                object(what); return r;
            }
            if (button == BtnB) { remove(Rocket); return r; }
            if (rockets(0) >= kGoals && !(c & Rocket)) { r.message = GoalsFull; return r; }
            object(Rocket); return r; }
        case Pits:
            if (button > BtnB) return r;
            if (button == BtnB) { remove(Pit); return r; }
            object(Pit); return r;
        default: return r;
        }
    }
    // SaveOK (0x03002F80). A puzzle is ready only once its solution has worked in Play.
    bool ready(int kind, bool solved = false) const {
        const bool gate = count(Gate, Gate) > 0;
        switch (kind) {
        case FourPlayer: return gate && rockets(0) && rockets(1) && rockets(2) && rockets(3);
        case Team: case CatSoccer: return gate && rockets(0) == 2 && rockets(1) == 2;
        case HundredMice: return gate;
        case Puzzle: return solved;
        default: return true;
        }
    }
    int whyNot(int kind) const {   // what File's Save says to a board that is not ready
        const bool gate = count(Gate, Gate) > 0;
        if (kind == Puzzle) return NotSolved;
        if (!gate || kind == HundredMice) return NeedHatch;
        return kind == FourPlayer ? NeedFour : kind == Team ? NeedTeam : NeedSoccer;
    }
    int playRefusal(int kind) const { if ((kind >= GetMice && kind <= LunchTime) || kind == Puzzle) return mice() ? None : NoMouse; return ready(kind) ? None : whyNot(kind); }

    // The board for the port's own engine. Battle boards and the two Challenge kinds with hatches have owners and hatches; the others are puzzle boards.
    Stage stage(int kind) const {
        static constexpr int heading[4] = {3, 0, 1, 2}; Stage s{}; int seen[2] = {0, 0};
        for (int y = 0; y < kRows; ++y) for (int x = 0; x < kCols; ++x) {
            const uint16_t c = at(x, y); uint8_t& t = s.tiles[y * kCols + x];
            if (c & Pit) t = T_Hole; else if (c & Mouse) t = (uint8_t)(T_MouseS + heading[c & 3]); else if (c & Cat) t = (uint8_t)(T_CatS + heading[c & 3]); else if (c & Gate) t = (uint8_t)(5 + heading[c & 3]);
            else if (c & Rocket) { int owner = c & 3; if (kind == Team) { owner &= 1; owner += 2 * (seen[owner]++ & 1); } t = (uint8_t)(1 + owner); }   // the second rocket of a team belongs to its second player
            s.hw[y * kCols + x] = (c & WallN) != 0; s.vw[y * 13 + x] = (c & WallW) != 0;
            if (y == kRows - 1) s.hw[kRows * kCols + x] = (c & WallS) != 0;
            if (x == kCols - 1) s.vw[y * 13 + kCols] = (c & WallE) != 0;
        }
        return s;
    }
    struct Placed { int x, y, dir; };
    std::vector<Placed> solution() const {
        static constexpr int heading[4] = {3, 0, 1, 2}; std::vector<Placed> out;
        for (int y = 0; y < kRows; ++y) for (int x = 0; x < kCols; ++x) if (at(x, y) & Arrow) out.push_back({x, y, heading[at(x, y) >> 2 & 3]});
        return out;
    }
    static GbaStage fromPuzzle(const Stage& s, const std::vector<Placed>& arrows) {   // a puzzle of Puzzle Edit
        static constexpr int direction[4] = {1, 2, 3, 0}; GbaStage g;
        for (int y = 0; y < kRows; ++y) for (int x = 0; x < kCols; ++x) {
            const uint8_t t = s.tiles[y * kCols + x]; uint16_t c = 0;
            if (t == T_Hole) c = Pit; else if (t == T_Rocket) c = Rocket; else if (t >= T_MouseS && t < T_MouseS + 4) c = (uint16_t)(Mouse | direction[t - T_MouseS]); else if (t >= T_CatS && t < T_CatS + 4) c = (uint16_t)(Cat | direction[t - T_CatS]);
            if (s.hw[y * kCols + x]) c |= WallN; if (s.hw[(y + 1) * kCols + x]) c |= WallS; if (s.vw[y * 13 + x]) c |= WallW; if (s.vw[y * 13 + x + 1]) c |= WallE;
            g.at(x, y) = c;
        }
        for (const Placed& a : arrows) if (a.x >= 0 && a.x < kCols && a.y >= 0 && a.y < kRows) g.at(a.x, a.y) = (uint16_t)((g.at(a.x, a.y) & 0xff03) | Arrow | direction[a.dir & 3] << 2);
        return g;
    }

    std::vector<uint8_t> serialize(int kind) const {   // the port's file: a mark, the kind, the cells as in the ROM, the comment
        std::vector<uint8_t> out(kSerializedBytes, 0); static constexpr char mark[5] = "CCRB"; std::copy(mark, mark + 4, out.begin()); out[4] = 1; out[5] = (uint8_t)kind;
        for (int i = 0; i < kCells; ++i) { out[(size_t)(8 + 2 * i)] = (uint8_t)cells[(size_t)i]; out[(size_t)(9 + 2 * i)] = (uint8_t)(cells[(size_t)i] >> 8); }
        for (size_t i = 0; i < name.size() && i < (size_t)kNameLength; ++i) out[8 + 2 * kCells + i] = (uint8_t)name[i];
        return out;
    }
    static bool deserialize(const std::vector<uint8_t>& data, int kind, GbaStage& out) {
        if (data.size() != kSerializedBytes || !std::equal(data.begin(), data.begin() + 4, "CCRB") || data[4] != 1 || data[5] != kind) return false;
        for (int i = 0; i < kCells; ++i) { const uint16_t c = (uint16_t)(data[(size_t)(8 + 2 * i)] | data[(size_t)(9 + 2 * i)] << 8); out.cells[(size_t)i] = c; }
        out.name.clear(); for (size_t i = 8 + 2 * kCells; i < data.size() && data[i]; ++i) out.name += data[i] >= 0x20 && data[i] < 0x7f ? (char)data[i] : ' ';
        return out.valid(kind);
    }
    bool valid(int kind) const {   // a damaged file does not reach the game
        for (const uint16_t c : cells) { const int n = !!(c & Cat) + !!(c & Mouse) + !!(c & Pit) + !!(c & Rocket) + !!(c & Gate); if (n > 1 || (c & 0xc00)) return false; }
        if (count(Gate, Gate) > kGates || mice() > kMice || count(Cat, Cat) > kCats || count(Arrow, Arrow) > kArrows || count(Rocket, Rocket) > kGoals) return false;
        return ready(kind, true);
    }
    bool operator==(const GbaStage& o) const { return cells == o.cells && name == o.name; }
};
} // namespace ccr
