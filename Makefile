CXX ?= g++
CXXFLAGS ?= -std=c++17 -Wall -Wextra -O2 -pthread

beacon: src/main.cpp
	$(CXX) $(CXXFLAGS) $< -o $@

run: beacon
	./beacon

clean:
	rm -f beacon
