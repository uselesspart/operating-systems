.PHONY: all test
all:
	bash build.sh
test: all
	./lab3 --items 256 --threads 4 --repeats 2 --capacity 7
