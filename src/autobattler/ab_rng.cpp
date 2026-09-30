#include "autobattler/ab_core.h"

namespace ab {

void rngSeed(Rng* rng, unsigned int seed)
{
	rng->state = seed ^ 0xA3C59AC3u;
	if (rng->state == 0) {
		rng->state = 1;
	}
}

unsigned int rngNext(Rng* rng)
{
	unsigned int x = rng->state;
	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	rng->state = x;
	return x;
}

int rngRange(Rng* rng, int n)
{
	if (n <= 0) {
		return 0;
	}
	return (int)(rngNext(rng) % (unsigned int)n);
}

} // namespace ab
