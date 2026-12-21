# Sender GPS

The Lua tool runs on HelloRadio V12 with Fusion R52 or later. Fusion R54 adds
background recording and the flight trail. Copy `txgps.lua` to `SCRIPTS/TOOLS/`
on the SD card. Copy `finder.lua`, `map.lua`, `navigation.lua` and `search.lua`
to `SCRIPTS/TXGPS/`. Place the generated map files in `SCRIPTS/TXGPS/MAPS/`.

## Finding a model

Set AUX1 to GPS and discover the model's GPS telemetry sensor in EdgeTX.
Open **Tools → Sender GPS → Karte**. The blue circle is the radio and the
diamond is the model. The distance and bearing are relative to the live radio
position, with north at the top. Turn the wheel to zoom, or press Enter to fit
both positions. The close-range search grid works outside the German map tiles.

Open the **Suche** tab for a larger bearing and distance display that works
without the map files. North stays at the top. A blue dot shows the direction
of travel once the radio has moved far enough for GPS to measure it. Below
10 metres, the view switches to a proximity indicator because small GPS errors
can cause large changes in bearing. The view shows the age and coordinates of
a saved target even when the radio has yet to get a new GPS fix.

After telemetry loss, the diamond marks the last received model position.
On R54, the firmware records up to the last 30 seconds in the background,
including while the GPS tool is closed. The trail is frozen at the last fix,
and a gap in GPS reception starts a new line segment when the fix returns.
The card stores alternating snapshots per model under `LOGS/GPS`, at most
ten seconds apart during reception and again at link loss or normal shutdown.
An abrupt power cut can leave the last periodic snapshot in place.

On R52 and R53 the tool can display the cached telemetry position if opened
after a loss. It saves that position per model while the tool is open.

## Building the offline maps

Install Pillow, NumPy, Shapely 2 and Brotli. Put the following inputs in a
local `sources` directory.

- Natural Earth v5.1.2 GeoJSON for `ne_110m_admin_0_countries`,
  `ne_50m_admin_0_countries`, `ne_10m_roads`, `ne_10m_lakes`,
  `ne_10m_rivers_lake_centerlines` and `ne_10m_populated_places_simple`.
  [Natural Earth files](https://github.com/nvkelso/natural-earth-vector/tree/v5.1.2/geojson)
- `postleitzahlen.geojson.br` from the 2026.02 German postcode extract.
  [OpenStreetMap extract](https://github.com/yetzt/postleitzahlen/releases/tag/2026.02)
- GeoNames' German postal-code download saved as `de-geonames.zip`.
  [GeoNames downloads](https://download.geonames.org/export/zip/)

```sh
python3 tools/v12_sender_gps/build_map.py sources SCRIPTS/TXGPS/MAPS
```

The maps use Natural Earth public-domain data and GeoNames data under CC BY
4.0. The German postcode database and the postcode geometry in the detail
maps are derived from OpenStreetMap and distributed under the ODbL 1.0.
Include attribution for OpenStreetMap contributors and GeoNames with the
generated map package. The postcode lookup uses a 160-metre raster, so the
display describes its result as approximate.
