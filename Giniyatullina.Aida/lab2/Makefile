transports := $(basename $(notdir $(wildcard src/conn_*.cpp)))
types := $(patsubst conn_%,%,$(transports))

.PHONY: all clean test

all:
	./build.sh

test:
	./run_tests.sh

clean:
	$(RM) $(addprefix host_,$(types)) $(addprefix client_,$(types))
	$(RM) -r build