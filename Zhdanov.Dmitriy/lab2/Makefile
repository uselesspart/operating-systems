BUILD_DIR ?= build
CMAKE_FLAGS ?=

.PHONY: all clean

all:
	cmake -S . -B $(BUILD_DIR) -DCMAKE_BUILD_TYPE=Release $(CMAKE_FLAGS)
	cmake --build $(BUILD_DIR) -j
	rm -f host_* client_*
	find $(BUILD_DIR) -maxdepth 1 -type f -name 'host_*' -exec cp {} . \;
	find $(BUILD_DIR) -maxdepth 1 -type f -name 'client_*' -exec cp {} . \;

clean:
	rm -rf $(BUILD_DIR) bin host_* client_*
