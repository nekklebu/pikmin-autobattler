#include "autobattler/ab_core.h"

namespace ab {

namespace {

int iabs(int v) { return v < 0 ? -v : v; }

// Axial q for an "odd-r" offset hex. Rows are never negative, so the
// division is exact and safe on both compilers.
int axialQ(int col, int row) { return col - (row - (row & 1)) / 2; }

// Neighbour offsets (col, row) for even and odd rows: E, W, NW, NE, SW, SE.
const signed char kEven[6][2] = { { 1, 0 }, { -1, 0 }, { -1, -1 }, { 0, -1 }, { -1, 1 }, { 0, 1 } };
const signed char kOdd[6][2]  = { { 1, 0 }, { -1, 0 }, { 0, -1 }, { 1, -1 }, { 0, 1 }, { 1, 1 } };

} // namespace

int hexIndex(int col, int row)
{
	if (col < 0 || col >= BOARD_COLS || row < 0 || row >= BOARD_ROWS) {
		return NONE;
	}
	return row * BOARD_COLS + col;
}

int hexCol(int hex) { return hex % BOARD_COLS; }

int hexRow(int hex) { return hex / BOARD_COLS; }

int hexDistance(int a, int b)
{
	int dq = axialQ(hexCol(a), hexRow(a)) - axialQ(hexCol(b), hexRow(b));
	int dr = hexRow(a) - hexRow(b);
	return (iabs(dq) + iabs(dr) + iabs(dq + dr)) / 2;
}

int hexNeighbors(int hex, int out[6])
{
	int col                  = hexCol(hex);
	int row                  = hexRow(hex);
	const signed char(*d)[2] = (row & 1) ? kOdd : kEven;
	int count                = 0;
	for (int i = 0; i < 6; i++) {
		int n = hexIndex(col + d[i][0], row + d[i][1]);
		if (n != NONE) {
			out[count++] = n;
		}
	}
	return count;
}

// A 180 degree turn of the board, which keeps hex adjacency in odd-r layout.
int hexMirror(int hex) { return HEXES - 1 - hex; }

int hexStepToward(int from, int target, int range, const unsigned char blocked[HEXES])
{
	if (hexDistance(from, target) <= range) {
		return from;
	}

	const signed char UNSEEN = -2;
	signed char prev[HEXES];
	int queue[HEXES];
	for (int i = 0; i < HEXES; i++) {
		prev[i] = UNSEEN;
	}
	prev[from] = NONE;
	queue[0]   = from;
	int head = 0, tail = 1;

	while (head < tail) {
		int cur = queue[head++];
		int nb[6];
		int n = hexNeighbors(cur, nb);
		for (int k = 0; k < n; k++) {
			int h = nb[k];
			if (prev[h] != UNSEEN || blocked[h]) {
				continue;
			}
			prev[h] = (signed char)cur;
			if (hexDistance(h, target) <= range) {
				while (prev[h] != from) {
					h = prev[h];
				}
				return h;
			}
			queue[tail++] = h;
		}
	}
	return NONE;
}

} // namespace ab
