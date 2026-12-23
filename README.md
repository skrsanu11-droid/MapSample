# MapSample

Qt 5.14.2 offline India map application for 64-bit Windows. The application uses a QWidget with a QML map and vector MBTiles data.

## Download and restore the map

Install Git, Git LFS and Python 3.8 or newer. Allow about 15 GB of free disk space for the Git LFS cache, downloaded parts and restored map.

Open PowerShell and run these commands in a directory where you want the project cloned.

```powershell
git lfs install
git clone https://github.com/skrsanu11-droid/MapSample.git
cd MapSample
git lfs pull
python qtmap/restore_map.py
```

The map is stored as three Git LFS parts. The script combines them into `qtmap/runtime/india-20261222.mbtiles` and verifies its size and SHA-256 checksum. No ZIP extraction is needed. If the destination already exists, the script stops without overwriting it.

## Run offline

From the repository directory, run

```powershell
.\qtmap\runtime\qmap-detail.exe
```

The repository includes the executable, Qt and MinGW DLLs, and Qt plugins. Keep the `runtime` directory together. Once the map has been restored, viewing it requires no internet connection. Windows location permissions and a location provider are needed for **Current GPS**.

Hover to see coordinates, click a named feature for details, and use **Data Patterns** to return to the approximate SIPCOT IT Park reference point.

## Troubleshooting

- If the map parts are small text files beginning with `version https://git-lfs.github.com/spec/v1`, run `git lfs pull` again before restoring.
- If restoration reports a checksum mismatch, check that the LFS download completed and that sufficient disk space is available.
- If `python` is not recognized, install Python 3 and enable it on PATH, or use `py -3 qtmap/restore_map.py`.
- If the executable cannot find a DLL or plugin, keep the supplied runtime directory structure intact.

## Build from source

Open `qtmap/qmap.pro` in Qt Creator with a Qt 5.14.2 desktop kit. The project requires Qt Widgets, QML, Quick, Quick Widgets, Qt SQL and zlib. Windows GPS integration uses the Windows Location API.

The map is derived from the [Protomaps basemap](https://docs.protomaps.com/basemaps/downloads) and [OpenStreetMap](https://www.openstreetmap.org/copyright). Native data ends at zoom 15. Higher zoom levels enlarge the available detail.
