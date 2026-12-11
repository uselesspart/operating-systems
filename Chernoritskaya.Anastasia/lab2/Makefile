.PHONY: all clean test

all:
	./build.sh

clean:
	rm -rf build
	rm -f host_* client_* unit_tests

test: all
	./run_tests.sh