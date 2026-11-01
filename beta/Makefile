CXX ?= c++
CXXFLAGS ?= -std=c++20 -O2 -Wall -Wextra -Wpedantic

.PHONY: all check native clean
all: bsdr
bsdr: bsdr.cpp rtl_input.hpp manual_profile.hpp control_calibration.hpp
	$(CXX) $(CXXFLAGS) $< -o $@
check: bsdr
	./bsdr --self-test
	python3 test_terminal.py ./bsdr
	python3 test_aliases.py ./bsdr
clean:
	rm -f bsdr

native:
	./native/build.sh
