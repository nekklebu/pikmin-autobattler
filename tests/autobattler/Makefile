# Native build of the autobattler rules core and its tests (host g++).
#   make test          build and run every test
#   make test_combat   build one test; ./test_combat runs it
#   make sim           headless whole-game simulator (see sim.cpp)
#
# -iquote keeps the decomp's include/ out of <system> lookups, so the game's
# own libc headers never shadow the host's.

CXX      ?= g++
CXXFLAGS ?= -std=c++98 -O2 -g -Wall -Wextra -Werror -fno-exceptions -fno-rtti -iquote ../../include
SRC      := ../../src/autobattler
BASE     := $(SRC)/ab_rng.cpp $(SRC)/ab_hex.cpp
ALL      := $(BASE) $(SRC)/ab_data.cpp $(SRC)/ab_combat.cpp $(SRC)/ab_traits.cpp \
            $(SRC)/ab_shop.cpp $(SRC)/ab_bot.cpp $(SRC)/ab_game.cpp

# Each test links only the modules it needs, so modules can be written in parallel.
TESTS := test_hex test_combat test_shop test_traits test_game

test_hex:    test_hex.cpp $(BASE)
test_combat: test_combat.cpp $(BASE) $(SRC)/ab_combat.cpp
test_shop:   test_shop.cpp $(BASE) $(SRC)/ab_shop.cpp
test_traits: test_traits.cpp $(BASE) $(SRC)/ab_traits.cpp $(SRC)/ab_data.cpp
test_game:   test_game.cpp $(ALL)
sim:         sim.cpp $(ALL)

$(TESTS) sim: ab_test.h ../../include/autobattler/ab_core.h
	$(CXX) $(CXXFLAGS) -o $@ $(filter %.cpp,$^)

test: $(TESTS)
	@for t in $(TESTS); do echo "== $$t"; ./$$t || exit 1; done

clean:
	rm -f $(TESTS) sim

.PHONY: test clean
