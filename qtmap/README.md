# Qt offline map

Qt 5.14.2 QWidget application with a QML map, vector MBTiles rendering, GPS location and coordinate inspection.

## Build

Open `qmap.pro` in Qt Creator with a Qt 5.14.2 desktop kit. The project requires Qt Widgets, QML, Quick, Quick Widgets, Qt SQL and zlib. The Windows GPS integration uses the Windows Location API.

## Run

The local `runtime` folder contains the deployed executable, Qt and MinGW DLLs, plugins and the latest India MBTiles archive. Run `runtime/qmap-detail.exe`.

Hover to see coordinates, click a named feature for details, and use **Current GPS** to request a Windows location fix. **Data Patterns** returns to the approximate SIPCOT IT Park reference point.

The map is derived from the [Protomaps basemap](https://docs.protomaps.com/basemaps/downloads) and [OpenStreetMap](https://www.openstreetmap.org/copyright). Native data ends at zoom 15. Higher zoom levels enlarge the available detail.

## Windows runtime and offline map

The repository includes the deployed executable, Qt and MinGW DLLs, and Qt plugins in `runtime`. The India MBTiles archive is stored in Git LFS parts in `maps` because it exceeds the per-file limit on some GitHub plans.

After cloning, install Git LFS and run `git lfs pull` from the repository root. Then run `python qtmap/restore_map.py` from the repository root to restore the archive into `qtmap/runtime`. The script checks its size and SHA-256. Launch `qtmap/runtime/qmap-detail.exe`.
