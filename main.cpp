#include <QApplication>
#include <QLabel>

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);

    QLabel label("Welcome to AETHER_16X16!");
    label.resize(400, 200);
    label.setWindowTitle("AETHER_16X16");
    label.show();

    return app.exec();
}