.PHONY: all test clean rebuild

all:
	./build.sh

test:
	@echo "Тесты не предусмотрены. Проверьте вручную:"
	@echo "  ./host_mq  ./host_fifo  ./host_sock"

clean:
	rm -rf build host_mq host_fifo host_sock

rebuild: clean all
