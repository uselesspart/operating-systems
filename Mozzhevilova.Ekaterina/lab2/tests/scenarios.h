#pragma once
#include <iostream>

static void setupTest(QWidget& window, bool host, pid_t child) {
    auto* history = window.findChild<QListWidget*>();
    auto* input = window.findChild<QLineEdit*>();
    auto* send = window.findChild<QPushButton*>();
    auto* personal = window.findChild<QCheckBox*>();
    auto* status = window.findChild<QLabel*>();
    const QString test = qEnvironmentVariable("SCENARIO");
    if (test == "messages") {
        QTimer::singleShot(100, &window, [=] {
            input->setText("   ");
            send->click();
            input->setText(QString(1025, QChar(0x410)));
            send->click();
            input->setText(host ? "Привет от хоста" : "Привет от клиента");
            send->click();
        });
        QTimer::singleShot(400, &window, [=] {
            personal->setChecked(true);
            input->setText(host ? "Хост лично" : "Клиент лично");
            send->click();
        });
        QTimer::singleShot(900, &window, [=] {
            if (history->count() != 4 || !send->isEnabled()) return;
            QStringList texts;
            qint64 last = 0;
            for (int i = 0; i < 4; ++i) {
                auto* item = history->item(i);
                auto key = item->data(Qt::UserRole).toLongLong();
                if (key < last) return;
                last = key;
                auto lines = item->text().split('\n');
                if (lines.size() != 2 || lines[0].contains("лично") != lines[1].endsWith("лично")) return;
                texts << lines[1];
            }
            if (texts.contains("Привет от хоста") && texts.contains("Привет от клиента") &&
                texts.contains("Хост лично") && texts.contains("Клиент лично"))
                std::cout << (host ? "host" : "client") << " OK" << std::endl;
        });
        if (host) QTimer::singleShot(1400, qApp, &QApplication::quit);
        return;
    }
    if (!host) {
        if (test == "close") QTimer::singleShot(100, &window, &QWidget::close);
        return;
    }
    if (test == "timeout") {
        QTimer::singleShot(200, &window, [=] {
            kill(child, SIGSTOP);
            input->setText("Тест");
            send->click();
        });
    }
    if (test == "timeout" || test == "idle") {
        int before = test == "timeout" ? 4000 : 55000;
        QTimer::singleShot(before, Qt::PreciseTimer, &window, [=] {
            if (!input->isEnabled() || kill(child, 0) != 0) qApp->exit(1);
        });
    }
    const int delay = test == "timeout" ? 6000 : test == "idle" ? 62000 : 1000;
    QTimer::singleShot(delay, Qt::PreciseTimer, &window, [=] {
        QString expected = test == "timeout" ? "Нет подтверждения за 5 секунд" :
                           test == "idle" ? "Клиент не писал одну минуту" : "Клиент вышел";
        bool passed = !send->isEnabled() && status->text() == expected &&
                      kill(child, 0) == -1 && errno == ESRCH;
        qApp->exit(passed ? 0 : 1);
    });
}
