CXX = c++
CPPFLAGS += -D_GNU_SOURCE -I.
CXXFLAGS += -std=c++17 -O2 -Wall -Wextra -Werror -pthread
LDLIBS += -pthread
HEADERS = $(wildcard *.hpp)

.PHONY: all test clean

all: lab3

lab3: main.cpp $(HEADERS)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) main.cpp $(LDFLAGS) $(LDLIBS) -o $@

stack_tests: tests/stacks.cpp $(HEADERS)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) tests/stacks.cpp $(LDFLAGS) $(LDLIBS) -o $@

test: lab3 stack_tests
	./stack_tests
	python3 tests/cli.py ./lab3

clean:
	rm -f lab3 stack_tests
