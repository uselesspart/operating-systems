.PHONY: all clean test

all:
	./build.sh

test:
	./tests/run_tests.sh

clean:
	rm -rf build bin
	find . -maxdepth 1 -type f -name 'host_*' ! -name '*.cpp' ! -name '*.h' -delete
	find . -maxdepth 1 -type f -name 'client_*' ! -name '*.cpp' ! -name '*.h' -delete
