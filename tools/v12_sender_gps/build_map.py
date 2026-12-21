#!/usr/bin/env python3
# V12 Fusion project. Distributed under the GNU GPL version 2. See LICENSE.
"""Build the Sender GPS offline map from Natural Earth, OSM and GeoNames data."""

import argparse
from collections import defaultdict
import gc
import json
import math
from pathlib import Path
import struct
import unicodedata
import zipfile

import brotli
import numpy as np
from PIL import Image, ImageDraw
from shapely import STRtree, box, make_valid, unary_union
from shapely.affinity import affine_transform
from shapely.geometry import Point, shape


ORIGIN_LON, ORIGIN_LAT = 4, 46
METRES_PER_LAT = 111195
METRES_PER_LON = 70000
MAP_WIDTH, MAP_HEIGHT = 304, 152
# West, south, east, north. The Lua marker uses the same bounds.
OVERVIEWS = (
    ("world", (-180, -90, 180, 90), 110),
    ("europe", (-24, 33, 54, 65), 50),
    ("germany", (-4.2, 46.5, 24.6, 55.7), 50),
)
LOCAL_WIDTH, LOCAL_HEIGHT = 930000, 1120000
PALETTE = ("#333a31", "#3a3f34", "#363d34", "#3c4034", "#333d34")
POSTCODE, ROAD, RIVER, SHORE = range(1, 5)


def features(path):
    payload = path.read_bytes()
    if path.suffix == ".br":
        payload = brotli.decompress(payload)
    return json.loads(payload)["features"]


def project(lon, lat):
    return (lon - ORIGIN_LON) * METRES_PER_LON, (lat - ORIGIN_LAT) * METRES_PER_LAT


def local_geometry(geometry):
    return affine_transform(geometry, (
        METRES_PER_LON, 0, 0, METRES_PER_LAT,
        -ORIGIN_LON * METRES_PER_LON, -ORIGIN_LAT * METRES_PER_LAT,
    ))


def parts(geometry, kind):
    if geometry.is_empty:
        return
    if geometry.geom_type == kind:
        yield geometry
    elif hasattr(geometry, "geoms"):
        for item in geometry.geoms:
            yield from parts(item, kind)


def overviews(source, target):
    for name, bounds, resolution in OVERVIEWS:
        west, south, east, north = bounds
        image = Image.new("RGB", (MAP_WIDTH, MAP_HEIGHT), "#1b2529")
        painter = ImageDraw.Draw(image)
        grid = {"world": 30, "europe": 10, "germany": 4}[name]

        def pixel(lon, lat):
            return (round((lon - west) / (east - west) * (MAP_WIDTH - 1)),
                    round((north - lat) / (north - south) * (MAP_HEIGHT - 1)))

        for lon in range(-180, 181, grid):
            painter.line((pixel(lon, south), pixel(lon, north)), fill="#263238")
        for lat in range(-90, 91, grid):
            painter.line((pixel(west, lat), pixel(east, lat)), fill="#263238")
        extent = box(*bounds)
        countries = features(source / f"ne_{resolution}m_admin_0_countries.geojson")
        for record in countries:
            props = record["properties"]
            iso = props.get("ADM0_A3", "-")
            geometry = shape(record["geometry"])
            if not geometry.intersects(extent):
                continue
            if not geometry.is_valid:
                geometry = make_valid(geometry)
            for poly in parts(geometry.intersection(extent), "Polygon"):
                points = [pixel(*coord) for coord in poly.exterior.coords]
                fill = "#796439" if iso == "DEU" else PALETTE[sum(map(ord, iso)) % len(PALETTE)]
                painter.polygon(points, fill=fill, outline="#4e5847")
                for ring in poly.interiors:
                    painter.polygon([pixel(*coord) for coord in ring.coords], fill="#1b2529")
        image.save(target / f"{name}.bmp")


def postcodes(source):
    extent = box(ORIGIN_LON, ORIGIN_LAT, 17.3, 56.0)
    records = []
    for item in features(source / "postleitzahlen.geojson.br"):
        code = str(item["properties"]["postcode"])
        if len(code) != 5 or not code.isdigit() or not int(code):
            continue
        geometry = shape(item["geometry"])
        if not geometry.is_valid:
            geometry = make_valid(geometry)
        records.extend((int(code), local_geometry(poly))
                       for poly in parts(geometry.intersection(extent), "Polygon"))
    return sorted(records, key=lambda record: record[0])


def postcode_lookup(records, output):
    # Store maximum run ends in each south-to-north row. Zero means no coverage.
    step = 160
    cols, rows = math.ceil(LOCAL_WIDTH / step), math.ceil(LOCAL_HEIGHT / step)
    grid = Image.new("I", (cols, rows))
    for code, poly in records:
        west, south, east, north = poly.bounds
        x, y = max(0, math.floor(west / step)), max(0, math.floor(south / step))
        end_x, end_y = min(cols - 1, math.ceil(east / step)), min(rows - 1, math.ceil(north / step))
        if end_x < x or end_y < y:
            continue
        mask = Image.new("1", (end_x - x + 1, end_y - y + 1))
        draw = ImageDraw.Draw(mask)

        def pixel(coords):
            return [(round(px / step - x - .5), round(py / step - y - .5))
                    for px, py in coords]

        draw.polygon(pixel(poly.exterior.coords), 1)
        for ring in poly.interiors:
            draw.polygon(pixel(ring.coords), 0)
        grid.paste(code, (x, y, end_x + 1, end_y + 1), mask)

    values = np.asarray(grid)
    index = bytearray()
    runs = bytearray()
    for row in values:
        index.extend(struct.pack("<I", len(runs)))
        ends = np.flatnonzero(row[:-1] != row[1:]) + 1
        for end in (*ends, cols):
            runs.extend(struct.pack("<HI", end, row[end - 1]))
    index.extend(struct.pack("<I", len(runs)))
    output.write_bytes(struct.pack("<4sHHH", b"PLZ1", step, cols, rows) + index + runs)


def names(source, postal):
    def normalized(name):
        return (name.replace("ä", "ae").replace("ö", "oe").replace("ü", "ue")
                .replace("Ä", "Ae").replace("Ö", "Oe").replace("Ü", "Ue").replace("ß", "ss"))

    def label(name):
        text = unicodedata.normalize("NFKD", normalized(name)).encode("ascii", "ignore")
        return text[:30].rstrip()

    major = []
    for record in features(source / "ne_10m_populated_places_simple.geojson"):
        properties = record["properties"]
        lon, lat = record["geometry"]["coordinates"]
        if 4 <= lon <= 17.3 and 46 <= lat <= 56:
            rank = max(18, min(100, round(math.log10(max(1, properties["pop_max"] or 1)) * 13)))
            major.append((*project(lon, lat), rank, label(properties["name"])))

    groups = defaultdict(list)
    postal_codes, postal_areas = zip(*postal)
    areas = STRtree(postal_areas)
    with zipfile.ZipFile(source / "de-geonames.zip") as archive:
        for line in archive.read("DE.txt").decode("utf-8").splitlines():
            fields = line.split("\t")
            if len(fields) >= 12 and fields[9] and fields[10]:
                lon, lat = float(fields[10]), float(fields[9])
                # Large recipients and PO boxes may have their own codes without a delivery area.
                if fields[1].isdigit() and any(
                    postal_codes[hit] == int(fields[1])
                    for hit in areas.query(Point(*project(lon, lat)), predicate="within")
                ):
                    groups[fields[2], fields[4]].append((lon, lat, fields[1]))
    local = list(major)
    for (name, _), samples in groups.items():
        name = label(name)
        if not name or len(name) < 3:
            continue
        lon = sum(item[0] for item in samples) / len(samples)
        lat = sum(item[1] for item in samples) / len(samples)
        rank = min(45, 18 + 4 * len({item[2] for item in samples}))
        local.append((*project(lon, lat), rank, name))
    return major, local


def context_layers(source):
    layers = []
    extent = box(ORIGIN_LON, ORIGIN_LAT, 17.3, 56.0)
    datasets = (
        ("ne_50m_admin_0_countries", SHORE),
        ("ne_10m_lakes", SHORE),
        ("ne_10m_roads", ROAD),
        ("ne_10m_rivers_lake_centerlines", RIVER),
    )
    for name, layer in datasets:
        for record in features(source / f"{name}.geojson"):
            properties = record["properties"]
            if layer == ROAD and properties.get("type") not in {"Major Highway", "Secondary Highway"}:
                continue
            geometry = shape(record["geometry"])
            if not geometry.intersects(extent):
                continue
            if geometry.geom_type in {"Polygon", "MultiPolygon"}:
                geometry = geometry.boundary
            for line in parts(geometry.intersection(extent), "LineString"):
                layers.append((layer, local_geometry(line)))
    return layers


def tiles(output, lines, labels, size, tolerance):
    # Each tile stores clipped polylines as tile-local 4-metre coordinates.
    cols, rows = math.ceil(LOCAL_WIDTH / size), math.ceil(LOCAL_HEIGHT / size)
    geometries = [line.simplify(tolerance, preserve_topology=False) for _, line in lines]
    tree = STRtree(geometries)
    towns = defaultdict(list)
    for x, y, rank, name in labels:
        i, j = int(x // size), int(y // size)
        if 0 <= i < cols and 0 <= j < rows:
            towns[i, j].append((x, y, rank, name))
    body = bytearray()
    index = bytearray()
    for j in range(rows):
        for i in range(cols):
            x, y = i * size, j * size
            area = box(x, y, x + size, y + size)
            paths = set()
            for position in tree.query(area, predicate="intersects"):
                layer = lines[position][0]
                for line in parts(geometries[position].intersection(area), "LineString"):
                    points = []
                    for px, py in line.coords:
                        point = (round((px - x) / 4), round((py - y) / 4))
                        if not points or point != points[-1]:
                            points.append(point)
                    for start in range(0, len(points) - 1, 254):
                        strip = tuple(points[start:start + 255])
                        paths.add((layer, min(strip, strip[::-1])))

            places = sorted(towns[i, j], key=lambda place: (-place[2], place[3], place[0], place[1]))
            payload = bytearray(struct.pack("<HH", len(paths), len(places)))
            for layer, path in sorted(paths):
                payload.extend(struct.pack("<BB", layer, len(path)))
                for point in path:
                    payload.extend(struct.pack("<HH", *point))
            for px, py, rank, town in places:
                payload.extend(struct.pack("<HHBB", round((px - x) / 4), round((py - y) / 4),
                                           rank, len(town)))
                payload.extend(town)
            index.extend(struct.pack("<II", len(body), len(payload) if paths or places else 0))
            if paths or places:
                body.extend(payload)
    output.write_bytes(struct.pack("<4sIHH", b"MAP1", size, cols, rows) + index + body)


def build(source, target):
    target.mkdir(parents=True, exist_ok=True)
    overviews(source, target)
    postal = postcodes(source)
    print(f"{len(postal)} postcode polygons", flush=True)
    postcode_lookup(postal, target / "postcodes.bin")
    gc.collect()
    context = context_layers(source)
    cities, settlements = names(source, postal)

    # Merge the two-digit postcode regions for the wider zoom.
    areas = defaultdict(list)
    for code, poly in postal:
        areas[code // 1000].append(poly.simplify(120, preserve_topology=True))
    coarse = [(POSTCODE, line) for polys in areas.values()
              for line in parts(unary_union(polys).boundary, "LineString")]
    tiles(target / "region.bin", coarse + context, cities, 64000, 380)
    print("Regional tiles built", flush=True)
    fine = [(POSTCODE, line) for _, poly in postal for line in parts(poly.boundary, "LineString")]
    tiles(target / "local.bin", fine + context, settlements, 24000, 100)
    print("Local tiles built", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("sources", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    build(args.sources, args.output)
