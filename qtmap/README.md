# Qt offline map

Qt 5.14.2 QWidget application with a QML map, vector MBTiles rendering, GPS location and coordinate inspection.

## Build

Open `qmap.pro` in Qt Creator with a Qt 5.14.2 desktop kit. The project requires Qt Widgets, QML, Quick, Quick Widgets, Qt SQL and zlib. The Windows GPS integration uses the Windows Location API.

## Run

The local `runtime` folder contains the deployed executable, Qt and MinGW DLLs, plugins and the latest India MBTiles archive. Run `runtime/qmap-detail.exe`.

Hover to see coordinates, click a named feature for details, and use **Current GPS** to request a Windows location fix. **Data Patterns** returns to the approximate SIPCOT IT Park reference point.

The map is derived from the [Protomaps basemap](https://docs.protomaps.com/basemaps/downloads) and [OpenStreetMap](https://www.openstreetmap.org/copyright). Native data ends at zoom 15. Higher zoom levels enlarge the available detail.

The runtime folder and large map archives are ignored by Git. They must be transferred separately to another computer.
