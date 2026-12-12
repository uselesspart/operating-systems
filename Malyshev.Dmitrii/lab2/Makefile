# `make` вызывает build.sh: собирает все host_* (по одному на каждый src/conn_*.cpp)
# и удаляет промежуточные файлы CMake. `bash` указан явно, чтобы сборка работала,
# даже если у build.sh нет права на выполнение.
.PHONY: all clean
all:
	bash build.sh

clean:
	rm -rf build host_* client_*
