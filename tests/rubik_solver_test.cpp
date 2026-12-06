// Solves 2,000 random scrambles and fails if any is left unsolved or needed the fallback.
#include "RubikCube.h"
#include <cstdio>

int main() {
    using namespace rubik;
    std::mt19937 rng(42);
    int fallbacks = 0;
    long total = 0;
    for (int n = 0; n < 2000; ++n) {
        const std::vector<int> scramble = RandomScramble(rng, 25);
        Colors c = SolvedColors();
        for (int m : scramble) ApplyMove(c, m);
        const std::vector<SolveStep> solution = Solve(c, scramble);
        for (const SolveStep& s : solution) ApplyMove(c, s.move);
        if (!IsSolved(c)) {
            std::printf("scramble %d was not solved\n", n);
            return 1;
        }
        if (!solution.empty() && solution.front().stage == 7) ++fallbacks;
        total += static_cast<long>(solution.size());
    }
    std::printf("2000 scrambles solved, %d fallbacks, %.1f moves on average\n", fallbacks, total / 2000.0);
    return fallbacks == 0 ? 0 : 1;
}
