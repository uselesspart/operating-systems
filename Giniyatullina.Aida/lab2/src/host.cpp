#include <QApplication>

#include <exception>
#include <iostream>

#include "host_window.hpp"
#include "ipc.hpp"

int main(int argc, char* argv[]) {
    try {
        const sigset_t signalMask = lab2::blockSignals(true);
        QApplication application(argc, argv);
        lab2::HostWindow window(signalMask);
        window.show();
        return application.exec();
    } catch (const std::exception& error) {
        std::cerr << "Ошибка хоста: " << error.what() << std::endl;
        return 1;
    }
}