#pragma once
#include <array>
#include <cstdint>
#include <random>
#include <string>
#include <vector>

// 3x3x3 cube as 54 stickers. Faces are U R F D L B (0..5); x points right, y up, z towards
// the viewer. A sticker's color is the face it belongs to when solved; centers never move.
namespace rubik {

constexpr int FACE_COUNT = 6;
constexpr int STICKER_COUNT = 54;
constexpr int MOVE_COUNT = 18;  // face * 3 + (quarter turns - 1)

struct Int3 { int x, y, z; };

struct Sticker {
    Int3 cubie;  // cubie position, each coordinate in -1..1
    int face;    // face the sticker sits on (its outward normal)
};

using Colors = std::array<uint8_t, STICKER_COUNT>;

const Sticker& StickerAt(int index);
const Int3& FaceNormal(int face);
Colors SolvedColors();
bool IsSolved(const Colors& c);

// Applies a move: face 0..5, quarterTurns 1..3 clockwise as seen looking at that face.
void ApplyMove(Colors& c, int move);
inline int MakeMove(int face, int quarterTurns) { return face * 3 + quarterTurns - 1; }
inline int MoveFace(int move) { return move / 3; }
inline int MoveTurns(int move) { return move % 3 + 1; }
std::string MoveName(int move);

std::vector<int> RandomScramble(std::mt19937& rng, int length);

struct SolveStep {
    int move;
    int stage;  // index into StageName
};

const char* StageName(int stage);

// Layer-by-layer solve (cross, first layer, middle layer, last layer orientation and
// permutation), searching over the standard beginner algorithms. Never fails: if a stage
// search gives up, the remaining moves undo `scramble` instead.
std::vector<SolveStep> Solve(const Colors& start, const std::vector<int>& scramble);

}  // namespace rubik
