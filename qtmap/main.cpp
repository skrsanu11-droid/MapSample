#include <QApplication>
#include <QMainWindow>
#include <QToolBar>
#include <QAction>
#include <QQuickWidget>
#include <QQmlEngine>
#include <QQmlError>
#include <QMessageBox>
#include <QFileDialog>
#include <QSettings>
#include <QStatusBar>
#include <QLabel>
#include <QDir>
#include <QCoreApplication>
#include <QTimer>
#include "mapcanvas.h"
#include "vectorrenderer.h"
#include "windowslocation.h"
#include <QSqlQuery>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    const QStringList command = app.arguments();
    const int testArg = command.indexOf(QStringLiteral("--render-tile"));
    if (testArg >= 0 && testArg + 2 < command.size()) {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"));
        db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
        db.setDatabaseName(command[testArg + 1]);
        if (!db.open()) return 2;
        QSqlQuery query(db);
        if (!query.exec(QStringLiteral("SELECT tile_data, zoom_level FROM tiles LIMIT 1")) || !query.next()) return 3;
        return renderVectorTile(query.value(0).toByteArray(), 0, 0, 0, query.value(1).toInt())
            .save(command[testArg + 2]) ? 0 : 4;
    }
    qmlRegisterType<MapCanvas>("OfflineMap", 1, 0, "MapCanvas");
    QMainWindow window;
    window.setWindowTitle(QStringLiteral("Offline Map"));
    auto *view = new QQuickWidget(&window);
    view->setResizeMode(QQuickWidget::SizeRootObjectToView);
    view->setSource(QUrl(QStringLiteral("qrc:/MapView.qml")));
    window.setCentralWidget(view);
    if (view->status() == QQuickWidget::Error) {
        QStringList errors;
        for (const QQmlError &error : view->errors()) errors << error.toString();
        QMessageBox::critical(&window, QStringLiteral("Map could not load"), errors.join('\n'));
        return 1;
    }
    MapCanvas *map = view->rootObject()->findChild<MapCanvas *>(QStringLiteral("mapCanvas"));
    if (!map) {
        QMessageBox::critical(&window, QStringLiteral("Map"), QStringLiteral("Map canvas could not be created."));
        return 1;
    }
    QSettings settings(QStringLiteral("QMap"), QStringLiteral("OfflineTiles"));
    QString directory = settings.value(QStringLiteral("directory"),
        QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("tiles"))).toString();
    bool tms = settings.value(QStringLiteral("tms"), false).toBool();
    bool vector = settings.value(QStringLiteral("vector"), false).toBool();
    const QDir appDir(QCoreApplication::applicationDirPath());
    const QStringList updates = appDir.entryList(QStringList() << "india-????????.mbtiles",
        QDir::Files, QDir::Name | QDir::Reversed);
    const QString bundled = appDir.filePath(updates.isEmpty() ? QStringLiteral("india.mbtiles") : updates.first());
    const QStringList arguments = app.arguments();
    const int fileArg = arguments.indexOf(QStringLiteral("--mbtiles"));
    if (fileArg >= 0 && fileArg + 1 < arguments.size()) {
        directory = arguments[fileArg + 1];
        vector = true;
    } else if (QFile::exists(bundled)) {
        directory = bundled;
        vector = true;
    }
    QString error;
    if (!vector || !map->setMbtiles(directory, &error)) {
        vector = false;
        map->setTiles(directory, tms);
    }
    // The public address is in SIPCOT IT Park. This is the park reference point.
    const double officeLat = 12.82590, officeLon = 80.21607;
    auto goToOffice = [map]() {
        map->setLocation(12.82590, 80.21607, QStringLiteral("Data Patterns area (approx.)"), 16);
    };
    goToOffice();
    auto *positionLabel = new QLabel(&window);
    auto showPosition = [positionLabel](double lat, double lon, const QString &source) {
        positionLabel->setText(QStringLiteral("%1  %2, %3").arg(source)
            .arg(lat, 0, 'f', 6).arg(lon, 0, 'f', 6));
    };
    showPosition(officeLat, officeLon, QStringLiteral("Preset"));
    window.statusBar()->addPermanentWidget(positionLabel);
    WindowsLocation location(&window);
    QObject::connect(&location, &WindowsLocation::position, &window, [&](double lat, double lon, double accuracy) {
        map->setLocation(lat, lon, QStringLiteral("Windows location"), 16);
        showPosition(lat, lon, QStringLiteral("Windows location"));
        window.statusBar()->showMessage(QStringLiteral("Location received · accuracy approximately %1 m").arg(accuracy, 0, 'f', 0), 8000);
    });
    QObject::connect(&location, &WindowsLocation::unavailable, &window, [&](const QString &message) {
        window.statusBar()->showMessage(message, 10000);
        QMessageBox::information(&window, QStringLiteral("Current GPS"), message);
    });
    auto updateStatus = [&window, map, &directory, &tms, &vector]() {
        window.statusBar()->showMessage(map->configured()
            ? QStringLiteral("%1 · %2").arg(vector ? QStringLiteral("Vector MBTiles")
                : tms ? QStringLiteral("TMS") : QStringLiteral("XYZ"), directory)
            : QStringLiteral("Select a folder containing z/x/y.png tiles"));
    };
    updateStatus();
    auto *toolbar = window.addToolBar(QStringLiteral("Map controls"));
    QAction *officeAction = toolbar->addAction(QStringLiteral("Data Patterns"));
    QObject::connect(officeAction, &QAction::triggered, &window, [&]() {
        goToOffice();
        showPosition(officeLat, officeLon, QStringLiteral("Preset"));
    });
    QAction *gpsAction = toolbar->addAction(QStringLiteral("Current GPS"));
    QObject::connect(gpsAction, &QAction::triggered, &window, [&]() {
        window.statusBar()->showMessage(QStringLiteral("Requesting Windows location…"));
        location.request(&window);
    });
    QAction *choose = toolbar->addAction(QStringLiteral("Choose tiles"));
    QAction *openMbtiles = toolbar->addAction(QStringLiteral("Open vector MBTiles"));
    QAction *tmsAction = toolbar->addAction(QStringLiteral("TMS rows"));
    tmsAction->setCheckable(true);
    tmsAction->setChecked(tms);
    tmsAction->setEnabled(!vector);
    QObject::connect(choose, &QAction::triggered, &window, [&]() {
        const QString selected = QFileDialog::getExistingDirectory(&window,
            QStringLiteral("Select tile root (contains zoom folders)"), directory);
        if (selected.isEmpty()) return;
        map->setTiles(selected, tms);
        if (!map->configured()) {
            QMessageBox::warning(&window, QStringLiteral("Offline tiles"),
                QStringLiteral("No valid z/x/y.png tiles were found in this folder."));
            map->setTiles(directory, tms);
            return;
        }
        directory = selected;
        vector = false;
        tmsAction->setEnabled(true);
        settings.setValue(QStringLiteral("directory"), directory);
        settings.setValue(QStringLiteral("vector"), false);
        updateStatus();
    });
    QObject::connect(openMbtiles, &QAction::triggered, &window, [&]() {
        const QString file = QFileDialog::getOpenFileName(&window,
            QStringLiteral("Open vector MBTiles"), QString(), QStringLiteral("MBTiles (*.mbtiles *.sqlite);;All files (*)"));
        if (file.isEmpty()) return;
        QString message;
        if (!map->setMbtiles(file, &message)) {
            QMessageBox::warning(&window, QStringLiteral("MBTiles"), message);
            return;
        }
        directory = file;
        vector = true;
        tmsAction->setEnabled(false);
        settings.setValue(QStringLiteral("directory"), directory);
        settings.setValue(QStringLiteral("vector"), true);
        updateStatus();
    });
    QObject::connect(tmsAction, &QAction::toggled, &window, [&](bool checked) {
        tms = checked;
        map->setTiles(directory, tms);
        settings.setValue(QStringLiteral("tms"), tms);
        updateStatus();
    });
    auto addControl = [toolbar, view](const QString &label, const char *method) {
        QAction *action = toolbar->addAction(label);
        QObject::connect(action, &QAction::triggered, view, [view, method]() {
            if (view->rootObject()) QMetaObject::invokeMethod(view->rootObject(), method);
        });
    };
    addControl(QStringLiteral("Zoom in"), "zoomIn");
    addControl(QStringLiteral("Zoom out"), "zoomOut");
    addControl(QStringLiteral("Reset"), "resetMap");
    window.resize(1000, 700);
    window.show();
    if (arguments.contains(QStringLiteral("--smoke-test")))
        QTimer::singleShot(5000, &app, &QCoreApplication::quit);
    return app.exec();
}
