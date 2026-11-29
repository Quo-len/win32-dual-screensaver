#include "RubikCube.h"
#include <algorithm>

namespace rubik {
namespace {

const Int3 NORMALS[FACE_COUNT] = { { 0, 1, 0 }, { 1, 0, 0 }, { 0, 0, 1 }, { 0, -1, 0 }, { -1, 0, 0 }, { 0, 0, -1 } };
const char FACE_LETTERS[] = "URFDLB";

int Dot(Int3 a, Int3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
bool Same(Int3 a, Int3 b) { return a.x == b.x && a.y == b.y && a.z == b.z; }
Int3 Cross(Int3 a, Int3 b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }

// Clockwise quarter turn seen from outside face n: -90 degrees about n.
Int3 TurnAbout(Int3 n, Int3 v) {
    const Int3 c = Cross(n, v);
    const int d = Dot(n, v);
    return { -c.x + n.x * d, -c.y + n.y * d, -c.z + n.z * d };
}

using Perm = std::array<uint8_t, STICKER_COUNT>;  // sticker i moves to perm[i]

struct Tables {
    Sticker stickers[STICKER_COUNT];
    Perm moves[MOVE_COUNT];

    int Find(Int3 cubie, Int3 normal) const {
        for (int i = 0; i < STICKER_COUNT; ++i) {
            if (Same(stickers[i].cubie, cubie) && Same(NORMALS[stickers[i].face], normal)) return i;
        }
        return -1;
    }

    Tables() {
        int n = 0;
        for (int f = 0; f < FACE_COUNT; ++f) {
            for (int a = -1; a <= 1; ++a) {
                for (int b = -1; b <= 1; ++b) {
                    for (int c = -1; c <= 1; ++c) {
                        const Int3 p = { a, b, c };
                        if (Dot(p, NORMALS[f]) == 1) stickers[n++] = { p, f };
                    }
                }
            }
        }
        for (int f = 0; f < FACE_COUNT; ++f) {
            Perm quarter;
            for (int i = 0; i < STICKER_COUNT; ++i) {
                const Sticker& s = stickers[i];
                quarter[i] = static_cast<uint8_t>(Dot(s.cubie, NORMALS[f]) == 1
                    ? Find(TurnAbout(NORMALS[f], s.cubie), TurnAbout(NORMALS[f], NORMALS[s.face]))
                    : i);
            }
            Perm p;
            for (int i = 0; i < STICKER_COUNT; ++i) p[i] = static_cast<uint8_t>(i);
            for (int t = 0; t < 3; ++t) {
                for (int i = 0; i < STICKER_COUNT; ++i) p[i] = quarter[p[i]];
                moves[f * 3 + t] = p;
            }
        }
    }
};

const Tables& T() {
    static const Tables tables;
    return tables;
}

Colors Apply(const Colors& c, const Perm& p) {
    Colors out;
    for (int i = 0; i < STICKER_COUNT; ++i) out[p[i]] = c[i];
    return out;
}

int Inverse(int move) { return MakeMove(MoveFace(move), 4 - MoveTurns(move)); }

std::vector<int> Parse(const char* text) {
    std::vector<int> out;
    for (const char* p = text; *p; ++p) {
        const char* f = std::find(FACE_LETTERS, FACE_LETTERS + FACE_COUNT, *p);
        if (f == FACE_LETTERS + FACE_COUNT) continue;
        int turns = 1;
        if (p[1] == '2') { turns = 2; ++p; }
        else if (p[1] == '\'') { turns = 3; ++p; }
        out.push_back(MakeMove(static_cast<int>(f - FACE_LETTERS), turns));
    }
    return out;
}

// The same algorithm performed with the cube turned so that face R (k = 1), B or L is in front.
std::vector<int> FromSide(const std::vector<int>& alg, int k) {
    static const int NEXT[FACE_COUNT] = { 0, 5, 1, 3, 2, 4 };  // F->R->B->L->F
    std::vector<int> out;
    for (int m : alg) {
        int f = MoveFace(m);
        for (int i = 0; i < k; ++i) f = NEXT[f];
        out.push_back(MakeMove(f, MoveTurns(m)));
    }
    return out;
}

std::vector<int> Reversed(const std::vector<int>& alg) {
    std::vector<int> out;
    for (auto it = alg.rbegin(); it != alg.rend(); ++it) out.push_back(Inverse(*it));
    return out;
}

std::vector<int> Repeat(const std::vector<int>& alg, int times) {
    std::vector<int> out;
    for (int i = 0; i < times; ++i) out.insert(out.end(), alg.begin(), alg.end());
    return out;
}

struct Macro {
    std::vector<int> moves;
    Perm perm;
    int group;  // two macros of the same group never follow each other (-1: no restriction)
};

struct MacroSet {
    std::vector<Macro> macros;
    bool singleMoves = false;  // also skip opposite faces in the wrong order

    void Add(const std::vector<int>& moves, int group) {
        Perm p;
        for (int i = 0; i < STICKER_COUNT; ++i) p[i] = static_cast<uint8_t>(i);
        for (int m : moves) {
            for (int i = 0; i < STICKER_COUNT; ++i) p[i] = T().moves[m][p[i]];
        }
        macros.push_back({ moves, p, group });
    }

    void AddUTurns() {
        for (int t = 1; t <= 3; ++t) Add({ MakeMove(0, t) }, 0);
    }
};

struct Search {
    const MacroSet& set;
    const std::vector<int>& goal;
    std::vector<int> path;
    long long budget;

    bool Done(const Colors& c) const {
        for (int i : goal) {
            if (c[i] != T().stickers[i].face) return false;
        }
        return true;
    }

    bool Skip(int last, int next) const {
        if (last < 0) return false;
        const int a = set.macros[last].group;
        const int b = set.macros[next].group;
        if (a >= 0 && a == b) return true;
        return set.singleMoves && (a + 3) % 6 == b && b < a;
    }

    bool Dfs(const Colors& c, int depth, int last) {
        if (Done(c)) return true;
        if (depth == 0 || --budget < 0) return false;
        for (int m = 0; m < static_cast<int>(set.macros.size()); ++m) {
            if (Skip(last, m)) continue;
            path.push_back(m);
            if (Dfs(Apply(c, set.macros[m].perm), depth - 1, m)) return true;
            path.pop_back();
        }
        return false;
    }
};

std::vector<int> CubieStickers(std::initializer_list<Int3> cubies) {
    std::vector<int> out;
    for (Int3 p : cubies) {
        for (int i = 0; i < STICKER_COUNT; ++i) {
            if (Same(T().stickers[i].cubie, p)) out.push_back(i);
        }
    }
    return out;
}

std::vector<int> UpStickers(std::initializer_list<Int3> cubies) {
    std::vector<int> out;
    for (int i : CubieStickers(cubies)) {
        if (T().stickers[i].face == 0) out.push_back(i);
    }
    return out;
}

struct Stage {
    const MacroSet* set;
    int maxDepth;
    std::vector<int> adds;  // stickers that must also be home after this step
    int stage;
};

struct Plan {
    MacroSet moves, corners, middle, yellowCross, orient, cornerPerm, edgePerm;
    std::vector<Stage> stages;

    Plan() {
        moves.singleMoves = true;
        for (int m = 0; m < MOVE_COUNT; ++m) moves.Add({ m }, MoveFace(m));

        corners.AddUTurns();
        const std::vector<int> sexy = Parse("R U R' U'");
        for (int k = 0; k < 4; ++k) {
            for (int times : { 1, 3, 5 }) corners.Add(FromSide(Repeat(sexy, times), k), 1 + k);
        }

        middle.AddUTurns();
        const std::vector<int> right = Parse("U R U' R' U' F' U F");
        const std::vector<int> left = Parse("U' L' U L U F U' F'");
        for (int k = 0; k < 4; ++k) {
            middle.Add(FromSide(right, k), -1);
            middle.Add(FromSide(left, k), -1);
        }

        yellowCross.AddUTurns();
        yellowCross.Add(Parse("F R U R' U' F'"), -1);

        orient.AddUTurns();
        orient.Add(Parse("R U R' U R U2 R'"), -1);
        orient.Add(Parse("R U2 R' U' R U' R'"), -1);

        cornerPerm.AddUTurns();
        const std::vector<int> aPerm = Parse("R' F R' B2 R F' R' B2 R2");
        cornerPerm.Add(aPerm, -1);
        cornerPerm.Add(Reversed(aPerm), -1);
        cornerPerm.Add(Parse("R U R' U' R' F R2 U' R' U' R U R' F'"), -1);

        edgePerm.AddUTurns();
        const std::vector<int> uPerm = Parse("R U' R U R U R U' R' U' R2");
        edgePerm.Add(uPerm, -1);
        edgePerm.Add(Reversed(uPerm), -1);

        const Int3 crossEdges[] = { { 0, -1, 1 }, { 1, -1, 0 }, { 0, -1, -1 }, { -1, -1, 0 } };
        const Int3 downCorners[] = { { 1, -1, 1 }, { 1, -1, -1 }, { -1, -1, -1 }, { -1, -1, 1 } };
        const Int3 middleEdges[] = { { 1, 0, 1 }, { 1, 0, -1 }, { -1, 0, -1 }, { -1, 0, 1 } };
        for (Int3 e : crossEdges) stages.push_back({ &moves, 8, CubieStickers({ e }), 0 });
        for (Int3 c : downCorners) stages.push_back({ &corners, 5, CubieStickers({ c }), 1 });
        for (Int3 e : middleEdges) stages.push_back({ &middle, 5, CubieStickers({ e }), 2 });
        stages.push_back({ &yellowCross, 7, UpStickers({ { 0, 1, 1 }, { 1, 1, 0 }, { 0, 1, -1 }, { -1, 1, 0 } }), 3 });
        stages.push_back({ &orient, 8, UpStickers({ { 1, 1, 1 }, { 1, 1, -1 }, { -1, 1, -1 }, { -1, 1, 1 } }), 4 });
        stages.push_back({ &cornerPerm, 6, CubieStickers({ { 1, 1, 1 }, { 1, 1, -1 }, { -1, 1, -1 }, { -1, 1, 1 } }), 5 });
        stages.push_back({ &edgePerm, 6, CubieStickers({ { 0, 1, 1 }, { 1, 1, 0 }, { 0, 1, -1 }, { -1, 1, 0 } }), 6 });
    }
};

constexpr int STAGE_UNSCRAMBLE = 7;
constexpr long long NODE_BUDGET = 3000000;

}  // namespace

const Sticker& StickerAt(int index) { return T().stickers[index]; }
const Int3& FaceNormal(int face) { return NORMALS[face]; }

Colors SolvedColors() {
    Colors c;
    for (int i = 0; i < STICKER_COUNT; ++i) c[i] = static_cast<uint8_t>(T().stickers[i].face);
    return c;
}

bool IsSolved(const Colors& c) { return c == SolvedColors(); }

void ApplyMove(Colors& c, int move) { c = Apply(c, T().moves[move]); }

std::string MoveName(int move) {
    std::string s(1, FACE_LETTERS[MoveFace(move)]);
    if (MoveTurns(move) == 2) s += '2';
    if (MoveTurns(move) == 3) s += '\'';
    return s;
}

std::vector<int> RandomScramble(std::mt19937& rng, int length) {
    std::vector<int> out;
    int last = -1;
    while (static_cast<int>(out.size()) < length) {
        const int m = static_cast<int>(rng() % MOVE_COUNT);
        const int f = MoveFace(m);
        if (last >= 0 && (f == last || ((last + 3) % 6 == f && f < last))) continue;
        out.push_back(m);
        last = f;
    }
    return out;
}

const char* StageName(int stage) {
    static const char* const NAMES[] = { "Cross", "First layer corners", "Middle layer", "Yellow cross",
        "Orient last layer", "Permute corners", "Permute edges", "Unscramble" };
    return NAMES[stage];
}

std::vector<SolveStep> Solve(const Colors& start, const std::vector<int>& scramble) {
    static const Plan plan;
    Colors c = start;
    std::vector<int> goal;
    std::vector<SolveStep> raw;
    bool ok = true;
    for (const Stage& st : plan.stages) {
        goal.insert(goal.end(), st.adds.begin(), st.adds.end());
        Search search{ *st.set, goal, {}, NODE_BUDGET };
        bool found = false;
        for (int depth = 0; depth <= st.maxDepth && !found && search.budget > 0; ++depth) {
            search.path.clear();
            found = search.Dfs(c, depth, -1);
        }
        if (!found) { ok = false; break; }
        for (int m : search.path) {
            c = Apply(c, st.set->macros[m].perm);
            for (int mv : st.set->macros[m].moves) raw.push_back({ mv, st.stage });
        }
    }
    if (!ok || !IsSolved(c)) {
        raw.clear();
        for (int m : Reversed(scramble)) raw.push_back({ m, STAGE_UNSCRAMBLE });
    }

    // Merge consecutive turns of the same face (R R -> R2, R R' -> nothing).
    std::vector<SolveStep> out;
    for (const SolveStep& s : raw) {
        if (!out.empty() && MoveFace(out.back().move) == MoveFace(s.move)) {
            const int turns = (MoveTurns(out.back().move) + MoveTurns(s.move)) % 4;
            if (turns == 0) out.pop_back();
            else out.back().move = MakeMove(MoveFace(s.move), turns);
        } else {
            out.push_back(s);
        }
    }
    return out;
}

}  // namespace rubik
