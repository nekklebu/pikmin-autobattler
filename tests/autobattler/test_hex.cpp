#include "autobattler/ab_core.h"
#include "ab_test.h"

using namespace ab;

static void testDistanceAndNeighbours()
{
	for (int a = 0; a < HEXES; a++) {
		int nb[6];
		int n = hexNeighbors(a, nb);
		CHECK(n >= 2 && n <= 6);
		for (int k = 0; k < n; k++) {
			CHECK_EQ(hexDistance(a, nb[k]), 1);
		}
		for (int b = 0; b < HEXES; b++) {
			CHECK_EQ(hexDistance(a, b), hexDistance(b, a));
			CHECK_EQ(hexDistance(a, b), hexDistance(hexMirror(a), hexMirror(b)));
		}
	}
	CHECK_EQ(hexIndex(-1, 0), NONE);
	CHECK_EQ(hexIndex(0, BOARD_ROWS), NONE);
	CHECK_EQ(hexMirror(hexIndex(0, 0)), hexIndex(BOARD_COLS - 1, BOARD_ROWS - 1));
}

static void testStepToward()
{
	unsigned char blocked[HEXES] = { 0 };
	int from   = hexIndex(3, 0);
	int target = hexIndex(3, 7);
	int d      = hexDistance(from, target);

	int step = hexStepToward(from, target, 1, blocked);
	CHECK_EQ(hexDistance(step, from), 1);
	CHECK_EQ(hexDistance(step, target), d - 1);
	CHECK_EQ(hexStepToward(target, target, 0, blocked), target);

	// A wall across row 2 with one gap at the right edge.
	for (int c = 0; c < BOARD_COLS - 1; c++) {
		blocked[hexIndex(c, 2)] = 1;
	}
	int at = from, steps = 0;
	while (hexDistance(at, target) > 1 && steps < HEXES) {
		at = hexStepToward(at, target, 1, blocked);
		CHECK(at != NONE && !blocked[at]);
		steps++;
	}
	CHECK_EQ(hexDistance(at, target), 1);

	// Fully walled off: no path.
	blocked[hexIndex(BOARD_COLS - 1, 2)] = 1;
	CHECK_EQ(hexStepToward(from, target, 1, blocked), NONE);
}

static void testRng()
{
	Rng a, b;
	rngSeed(&a, 42);
	rngSeed(&b, 42);
	for (int i = 0; i < 100; i++) {
		CHECK_EQ(rngNext(&a), rngNext(&b));
	}
	rngSeed(&a, 0);
	CHECK(rngNext(&a) != 0);
	for (int i = 0; i < 1000; i++) {
		int v = rngRange(&a, 7);
		CHECK(v >= 0 && v < 7);
	}
	CHECK_EQ(rngRange(&a, 0), 0);
}

// Indices off the board never reach a division and never index an array.
static void testOffBoard()
{
	unsigned char blocked[HEXES] = { 0 };
	int bad[4]                   = { NONE, -50, HEXES, HEXES + 40 };
	int nb[6];
	for (int i = 0; i < 4; i++) {
		CHECK_EQ(hexCol(bad[i]), NONE);
		CHECK_EQ(hexRow(bad[i]), NONE);
		CHECK_EQ(hexMirror(bad[i]), NONE);
		CHECK_EQ(hexNeighbors(bad[i], nb), 0);
		CHECK_EQ(hexDistance(bad[i], 0), HEXES);
		CHECK_EQ(hexDistance(0, bad[i]), HEXES);
		CHECK_EQ(hexStepToward(bad[i], 0, 1, blocked), NONE);
		CHECK_EQ(hexStepToward(0, bad[i], 1, blocked), NONE);
	}
	// Mirroring twice gives the hex back, and it never lands on itself.
	for (int h = 0; h < HEXES; h++) {
		CHECK_EQ(hexMirror(hexMirror(h)), h);
		CHECK(hexMirror(h) != h);
	}
	// Neighbours are symmetric: if b is next to a, a is next to b.
	for (int a = 0; a < HEXES; a++) {
		int n = hexNeighbors(a, nb);
		for (int k = 0; k < n; k++) {
			int back[6];
			int m     = hexNeighbors(nb[k], back);
			bool seen = false;
			for (int j = 0; j < m; j++) {
				if (back[j] == a) {
					seen = true;
				}
			}
			CHECK(seen);
		}
	}
}

int main()
{
	testOffBoard();
	testDistanceAndNeighbours();
	testStepToward();
	testRng();
	return ab_test_result();
}
