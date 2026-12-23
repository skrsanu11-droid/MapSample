India offline map for 64-bit Windows

After cloning the repository, run git lfs pull from the repository root.
Then run the following commands from the repository root

  python packages/IndiaMap-z14/restore_map.py
  .\packages\IndiaMap-z14\qmap-detail.exe

Python 3.8 or newer is required for restoration. The script combines the
two LFS parts into india.mbtiles and verifies its size and SHA-256. Allow
space for the LFS cache, downloaded parts and restored file.

Keep the executable, DLLs, plugins and india.mbtiles together when copying
the restored package to another PC. Map viewing works offline.

The vector map contains native zooms 0–14. Higher zooms enlarge available
tiles and cannot add detail from zoom 15. Current GPS requires Windows
location permissions and a location provider.

Map data is derived from the Protomaps basemap and OpenStreetMap contributors.
https://www.openstreetmap.org/copyright
