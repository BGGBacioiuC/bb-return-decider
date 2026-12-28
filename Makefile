CXX ?= c++
CXXFLAGS ?= -O3 -Wall -Wextra -Wpedantic
CPPFLAGS ?=
PYTHON ?= python3
COQC ?= coqc
COQCHK ?= coqchk
APP = build/search build/check
WALK = src/overlap.hpp
SEARCH = src/search.hpp src/sweep.hpp src/wall.hpp src/machine.hpp $(WALK)
CHECK = verify/left.hpp verify/wall.hpp verify/machine.hpp
THEORY = Pumping Tape Rules Return Code RulesSmoke

.PHONY: all clean test test-cpp proof test-proof busy-proof test-busy sanitize

all: $(APP)

build:
	mkdir -p build

build/search: src/search.cpp $(SEARCH) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 $< -o $@

build/check: verify/check.cpp $(CHECK) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 $< -o $@

build/overlap: tests/test_overlap.cpp $(WALK) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 -Isrc $< -o $@

build/differential: tests/differential.cpp $(CHECK) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 -Iverify $< -o $@

build/sweep: tests/sweep_differential.cpp $(SEARCH) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 -Isrc $< -o $@

test-cpp: all build/overlap build/differential build/sweep
	./build/overlap
	./build/differential
	./build/sweep --raw 100000 examples/231.tm examples/254.tm examples/403.tm
	$(PYTHON) tests/smoke.py ./build/check

test: test-cpp
	$(PYTHON) tests/pipeline.py
	$(PYTHON) tests/examples.py

sanitize:
	$(MAKE) clean
	$(MAKE) test CPPFLAGS="-DTEST_GUARD_PAGES" CXXFLAGS="-O1 -g -Wall -Wextra -fsanitize=undefined -fno-sanitize-recover=all"

proof: | build
	mkdir -p build/rocq
	cp $(addprefix proof/,$(addsuffix .v,$(THEORY))) build/rocq/
	cd build/rocq && set -e && for f in $(THEORY); do $(COQC) -q "$$f.v"; done
	cd build/rocq && $(COQCHK) -silent Code RulesSmoke

test-proof: all proof
	$(PYTHON) tests/test_proof.py

busy-proof: proof
	test -f "$(BUSYCOQ)/Individual62.vo" && test -f "$(BUSYCOQ)/Enumerate62Proof.vo"
	cp proof/BusyBridge.v build/rocq/
	cd build/rocq && $(COQC) -q -Q "$(BUSYCOQ)" BusyCoq -Q "$(BUSYCOQ)/BigInt" BigInt BusyBridge.v

test-busy: all busy-proof
	$(PYTHON) tests/test_busy.py "$(BUSYCOQ)"

clean:
	rm -rf build
