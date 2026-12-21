-- V12 Fusion project. Distributed under the GNU GPL version 2. See LICENSE.
local navigation = ...
local M = {}
local directory = "/SCRIPTS/TXGPS/MAPS/"
local left, top, width, height = 8, 52, 304, 152
local right, bottom = left + width - 1, top + height - 1
local midX, midY = left + (width - 1) / 2, top + (height - 1) / 2
local lonMetres, latMetres = 70000, 111195
local ink = lcd.RGB(241, 238, 219)
local muted = lcd.RGB(189, 191, 170)
local accent = lcd.RGB(239, 195, 86)
local radioInk = lcd.RGB(110, 211, 240)
local lastInk = lcd.RGB(238, 153, 99)
local earlyTrace = lcd.RGB(134, 116, 72)
local recentTrace = lcd.RGB(210, 170, 91)
local backdrop = lcd.RGB(35, 44, 37)
local outline = lcd.RGB(70, 76, 63)
local shadow = lcd.RGB(22, 21, 17)
local pens = {lcd.RGB(105, 117, 81), lcd.RGB(123, 108, 76),
              lcd.RGB(83, 133, 153), lcd.RGB(146, 151, 110)}
local levels = {
    {title = "Welt", file = "world", west = -180, south = -90, east = 180, north = 90},
    {title = "Europa", file = "europe", west = -24, south = 33, east = 54, north = 65},
    {title = "Deutschland", file = "germany", west = -4.2, south = 46.5, east = 24.6, north = 55.7},
    {title = "Region", file = "region", span = 110000, scale = 20000},
    {title = "Nahbereich", file = "local", span = 32000, scale = 5000},
    {title = "PLZ-Umgebung", file = "local", span = 12000, scale = 2000},
    {title = "Suche 3 km", file = "local", span = 3000, scale = 500},
    {title = "Suche 750 m", file = "local", span = 750, scale = 100},
    {title = "Suche 250 m", file = "local", span = 250, scale = 25},
}
local zoom, autoZoom = 1, true
local position, live, scene
local bitmaps = {}
local postalColumn, postalRow, postalCode

local function round(value)
    return math.floor(value + 0.5)
end

local function project(lat, lon)
    return (lon - 4) * lonMetres, (lat - 46) * latMetres
end

local shortLongitude = navigation.longitudeDelta

local function inside(view, lat, lon)
    return lat >= view.south and lat <= view.north and lon >= view.west and lon <= view.east
end

local function detailed(point)
    return point.lat >= 46.9 and point.lat <= 55.4 and point.lon >= 5 and point.lon <= 16.3
end

local function overviewCovers(level, sender, drone)
    return (not sender or inside(level, sender.lat, sender.lon))
        and (not drone or inside(level, drone.lat, drone.lon))
end

local function read(file, offset, length)
    if io.seek(file, offset) ~= 0 then return end
    local data = io.read(file, length)
    if data and #data == length then return data end
end

local function postcode(x, y)
    -- RLE rows indexed by projected metres. Keep the last grid cell in RAM.
    local column, row = math.floor(x / 160), math.floor(y / 160)
    if column == postalColumn and row == postalRow then return postalCode end
    postalColumn, postalRow, postalCode = column, row, nil
    local file = io.open(directory .. "postcodes.bin", "r")
    if not file then return end
    local header = read(file, 0, 10)
    if header then
        local magic, step, cols, rows = string.unpack("<c4I2I2I2", header)
        if magic == "PLZ1" and step == 160 and column >= 0 and column < cols and row >= 0 and row < rows then
            local lookup = read(file, 10 + row * 4, 8)
            if lookup then
                local start, finish = string.unpack("<I4I4", lookup)
                local length = finish - start
                if length > 0 and length <= 6 * cols and length % 6 == 0 then
                    local runs = read(file, 10 + (rows + 1) * 4 + start, length)
                    if runs then
                        for offset = 1, length, 6 do
                            local last, code = string.unpack("<I2I4", runs, offset)
                            if column < last then
                                if code > 0 and code <= 99999 then postalCode = code end
                                break
                            end
                        end
                    end
                end
            end
        end
    end
    io.close(file)
    return postalCode
end

local function screenX(view, x)
    return round(midX + (x - view.x) * view.scaleX)
end

local function screenY(view, y)
    return round(midY - (y - view.y) * view.scaleY)
end

local function appendLine(view, layer, ax, ay, bx, by)
    if (ax == bx and ay == by) or (ax < left and bx < left) or (ax > right and bx > right)
        or (ay < top and by < top) or (ay > bottom and by > bottom) then return end
    local lines = view.lines[layer]
    local n = #lines
    lines[n + 1], lines[n + 2], lines[n + 3], lines[n + 4] = ax, ay, bx, by
end

local function collectTile(view, data, tileX, tileY)
    local paths, labels, offset = string.unpack("<I2I2", data)
    for _ = 1, paths do
        if offset + 1 > #data then return end
        local layer, count
        layer, count, offset = string.unpack("<I1I1", data, offset)
        if not view.lines[layer] or offset + 4 * count - 1 > #data then return end
        local ax, ay
        for i = 1, count do
            local x, y
            x, y, offset = string.unpack("<I2I2", data, offset)
            local bx, by = screenX(view, tileX + x * 4), screenY(view, tileY + y * 4)
            if i > 1 then appendLine(view, layer, ax, ay, bx, by) end
            ax, ay = bx, by
        end
    end
    for _ = 1, labels do
        if offset + 5 > #data then return end
        local x, y, rank, length
        x, y, rank, length, offset = string.unpack("<I2I2I1I1", data, offset)
        if offset + length - 1 > #data then return end
        x, y = screenX(view, tileX + x * 4), screenY(view, tileY + y * 4)
        if x >= left + 4 and x <= right - 28 and y >= top + 8 and y <= bottom - 18 then
            view.labels[#view.labels + 1] = {
                x = x, y = y, rank = rank, name = string.sub(data, offset, offset + length - 1),
            }
        end
        offset = offset + length
    end
end

local function labelOrder(a, b)
    if a.rank ~= b.rank then return a.rank > b.rank end
    return math.abs(a.x - midX) + math.abs(a.y - midY) <
           math.abs(b.x - midX) + math.abs(b.y - midY)
end

local function visibleLabels(labels)
    table.sort(labels, labelOrder)
    local placed, seen = {}, {}
    for _, label in ipairs(labels) do
        local w = lcd.sizeText(label.name, SMLSIZE)
        local x = label.x + 4
        local y = label.y - 6
        if x <= midX + 9 and x + w >= midX - 9 and y <= midY + 9 and y + 13 >= midY - 9 then
            x = round(midX + 12)
        end
        local room = not seen[label.name] and x + w < right - 2
        for _, other in ipairs(placed) do
            if x < other.x + other.w + 5 and x + w + 5 > other.x
                and y < other.y + 14 and y + 14 > other.y then
                room = false
                break
            end
        end
        if room then
            placed[#placed + 1] = {x = x, y = y, w = w, name = label.name, dotX = label.x}
            seen[label.name] = true
            if #placed == 7 then break end
        end
    end
    return placed
end

local function localScene(level, x, y, center)
    local baseScale = (width - 1) / level.span
    local detail = detailed(center)
    local view = {
        level = level, detail = detail, x = x, y = y, lines = {{}, {}, {}, {}}, labels = {},
        scaleX = baseScale * latMetres * math.max(0.001, math.cos(math.rad(center.lat))) / lonMetres,
        scaleY = baseScale,
    }
    if not detail then return view end
    local file = io.open(directory .. level.file .. ".bin", "r")
    if not file then view.missing = true return view end
    local header = read(file, 0, 12)
    local magic, size, cols, rows
    if header then magic, size, cols, rows = string.unpack("<c4I4I2I2", header) end
    if magic ~= "MAP1" or size < 1000 or cols == 0 or rows == 0 then
        io.close(file)
        view.missing = true
        return view
    end
    local indexEnd = 12 + cols * rows * 8
    local spanX, spanY = width / (2 * view.scaleX), height / (2 * view.scaleY)
    for j = math.max(0, math.floor((y - spanY) / size)), math.min(rows - 1, math.floor((y + spanY) / size)) do
        for i = math.max(0, math.floor((x - spanX) / size)), math.min(cols - 1, math.floor((x + spanX) / size)) do
            local reference = read(file, 12 + (j * cols + i) * 8, 8)
            if reference then
                local start, length = string.unpack("<I4I4", reference)
                if length >= 4 and length <= 150000 then
                    local data = read(file, indexEnd + start, length)
                    if data then collectTile(view, data, i * size, j * size) end
                end
            end
        end
    end
    io.close(file)
    view.labels = visibleLabels(view.labels)
    return view
end

local function line(x1, y1, x2, y2, color)
    lcd.drawLineWithClipping(x1, y1, x2, y2, left, right, top, bottom, SOLID, color)
end

local function drawLocal(level, center)
    local x, y = project(center.lat, center.lon)
    if not scene or scene.level ~= level or scene.detail ~= detailed(center)
        or math.abs(screenX(scene, x) - midX) > 16
        or math.abs(screenY(scene, y) - midY) > 16 then
        scene = localScene(level, x, y, center)
    end
    lcd.drawFilledRectangle(left, top, width, height, backdrop)
    if not scene.detail or scene.missing or level.span <= 750 then
        for offset = 0, width / 2, 32 do
            line(round(midX - offset), top, round(midX - offset), bottom, outline)
            line(round(midX + offset), top, round(midX + offset), bottom, outline)
        end
        for offset = 0, height / 2, 32 do
            line(left, round(midY - offset), right, round(midY - offset), outline)
            line(left, round(midY + offset), right, round(midY + offset), outline)
        end
    end
    for layer, segments in ipairs(scene.lines) do
        for i = 1, #segments, 4 do
            line(segments[i], segments[i+1], segments[i+2], segments[i+3], pens[layer])
        end
    end
    for _, label in ipairs(scene.labels) do
        lcd.drawFilledRectangle(label.x - 1, label.y, label.w + 2, 13, backdrop)
        lcd.drawFilledRectangle(label.dotX - 1, label.y + 5, 2, 2, muted)
        lcd.drawText(label.x, label.y, label.name, SMLSIZE + ink)
    end
    local length = round(level.scale * scene.scaleY)
    local scaleText = level.scale >= 1000 and string.format("%d km", level.scale / 1000)
        or string.format("%d m", level.scale)
    lcd.drawFilledRectangle(left + 3, bottom - 21, math.max(36, length + 8), 20, shadow)
    lcd.drawText(left + 7, bottom - 20, scaleText, SMLSIZE + muted)
    lcd.drawFilledRectangle(left + 7, bottom - 6, length, 1, ink)
    lcd.drawFilledRectangle(left + 7, bottom - 8, 1, 3, ink)
    lcd.drawFilledRectangle(left + 6 + length, bottom - 8, 1, 3, ink)
    return scene.missing
end

local function drawOverview(level)
    if bitmaps[level.file] == nil then
        local image = Bitmap.open(directory .. level.file .. ".bmp")
        local w = Bitmap.getSize(image)
        bitmaps[level.file] = w > 0 and image or false
    end
    local image = bitmaps[level.file]
    if image then lcd.drawBitmap(image, left, top) end
    return not image
end

local function markerPosition(level, point)
    if not point then return end
    if level.span then
        local originLon = scene.x / lonMetres + 4
        local x = scene.x + shortLongitude(point.lon - originLon) * lonMetres
        return screenX(scene, x), screenY(scene, (point.lat - 46) * latMetres)
    end
    return left + round((point.lon - level.west) * (width - 1) / (level.east - level.west)),
           top + round((level.north - point.lat) * (height - 1) / (level.north - level.south))
end

local function drawTrace(level, trace, droneLive)
    if not trace or #trace < 2 then return end
    local lastX, lastY
    for i, point in ipairs(trace) do
        local x, y = markerPosition(level, point)
        if lastX and not point.gap and (level.span or math.abs(x - lastX) < width / 2)
            and math.max(math.abs(x), math.abs(y), math.abs(lastX), math.abs(lastY)) < 32000 then
            local color = i <= #trace / 2 and earlyTrace or (droneLive and recentTrace or lastInk)
            line(lastX, lastY, x, y, color)
        end
        lastX, lastY = x, y
    end
end

local function drawMarker(x, y, color, drone)
    if not x then return end
    local dx, dy = x - midX, y - midY
    local scale = math.min(1, (width / 2 - 11) / math.max(1, math.abs(dx)),
                           (height / 2 - 11) / math.max(1, math.abs(dy)))
    x, y = round(midX + dx * scale), round(midY + dy * scale)
    if scale < 1 then
        local length = math.sqrt(dx * dx + dy * dy)
        dx, dy = dx / length, dy / length
        local ax, ay = round(x - dx * 9 + dy * 5), round(y - dy * 9 - dx * 5)
        local bx, by = round(x - dx * 9 - dy * 5), round(y - dy * 9 + dx * 5)
        line(x, y, ax, ay, color)
        line(x, y, bx, by, color)
        line(ax, ay, bx, by, color)
    elseif drone then
        lcd.drawFilledCircle(x, y, 5, shadow)
        line(x, y - 5, x + 5, y, color)
        line(x + 5, y, x, y + 5, color)
        line(x, y + 5, x - 5, y, color)
        line(x - 5, y, x, y - 5, color)
        lcd.drawFilledCircle(x, y, 2, color)
    else
        line(x - 9, y, x + 9, y, color)
        line(x, y - 9, x, y + 9, color)
        lcd.drawFilledCircle(x, y, 6, shadow)
        lcd.drawCircle(x, y, 6, color)
        lcd.drawFilledCircle(x, y, 2, color)
    end
end

local function viewBounds(reference, sender, trace)
    local west, east, south, north = 0, 0, reference.lat, reference.lat
    local function include(point)
        local lon = shortLongitude(point.lon - reference.lon)
        west, east = math.min(west, lon), math.max(east, lon)
        south, north = math.min(south, point.lat), math.max(north, point.lat)
    end
    if sender then include(sender) end
    if trace then for _, point in ipairs(trace) do include(point) end end
    local center = {lat = (south + north) / 2, lon = shortLongitude(reference.lon + (west + east) / 2)}
    return center, (east - west) * latMetres * math.cos(math.rad(center.lat)), (north - south) * latMetres
end

local function fitLevel(east, north, drone, trace)
    if not drone then return 1 end
    if not position and (not trace or #trace < 2) then return 7 end
    for i = #levels, 4, -1 do
        local span = levels[i].span
        if east < span * 0.78 and north < span * height / width * 0.78 then return i end
    end
    for i = 3, 2, -1 do
        local covered = overviewCovers(levels[i], position, drone)
        if covered and trace then
            for _, point in ipairs(trace) do
                if not inside(levels[i], point.lat, point.lon) then covered = false break end
            end
        end
        if covered then return i end
    end
    return 1
end

local function relative(drone)
    if not position or not live or not drone then return end
    local distance, bearing = navigation.measure(position, drone)
    local label = navigation.distanceText(distance)
    if distance < 3 then return label end
    return label .. "  " .. navigation.bearingText(bearing)
end

function M.observe(gps, fix)
    live = fix and gps and type(gps.lat) == "number" and type(gps.lon) == "number"
        and gps.lat >= -90 and gps.lat <= 90 and gps.lon >= -180 and gps.lon <= 180
    if live and (not position or position.lat ~= gps.lat or position.lon ~= gps.lon
        or position.packet ~= gps.packets) then
        position = {lat = gps.lat, lon = gps.lon, updated = getTime(), packet = gps.packets}
    end
end

function M.draw(step, fit, drone, droneLive, age, trace)
    if fit then autoZoom = true end
    if step ~= 0 then autoZoom = false end
    local center, east, north = position, 0, 0
    if drone then center, east, north = viewBounds(drone, position, autoZoom and trace or nil) end
    if not center then
        zoom = 1
    elseif autoZoom then
        zoom = fitLevel(east, north, drone, trace)
    else
        local candidate = math.max(1, math.min(zoom + step, #levels))
        local skip = step == 0 and -1 or step
        while candidate > 1 and candidate < 4 and not overviewCovers(levels[candidate], position, drone) do
            candidate = candidate + skip
        end
        zoom = candidate
    end
    local level = levels[zoom]
    local heading = "Warte auf Positionsfix"
    if drone then
        heading = droneLive and "Drohne live" or "Letzter Drohnenpunkt " .. navigation.ageText(age)
    elseif live then
        heading = "Senderposition"
    elseif position then
        heading = "Letzter Senderfix " .. navigation.ageText(math.max(0, math.floor((getTime() - position.updated) / 100)))
    end
    lcd.drawText(right, 38, heading, RIGHT + SMLSIZE + muted)
    local missing, code
    if level.span then
        missing = drawLocal(level, center)
        local point = drone or position
        if detailed(point) then
            local x, y = project(point.lat, point.lon)
            code = postcode(x, y)
        end
    else
        scene = nil
        missing = drawOverview(level)
    end
    local title = level.title
    if drone and code then title = string.format("PLZ ca. %05d", code) end
    lcd.drawText(8, 34, title, BOLD + ink)

    lcd.drawRectangle(left, top, width, height, outline)
    if missing and not center then
        lcd.drawText(round(midX), 118, "Kartendaten fehlen", CENTER + accent)
    end
    if drone or level.span then
        lcd.drawFilledRectangle(left + 3, top + 3, 15, 15, shadow)
        lcd.drawText(left + 10, top + 4, "N", CENTER + SMLSIZE + ink)
    end

    local sx, sy = markerPosition(level, position)
    local dx, dy = markerPosition(level, drone)
    local droneInk = droneLive and accent or lastInk
    drawTrace(level, trace, droneLive)
    drawMarker(sx, sy, live and radioInk or muted, false)
    drawMarker(dx, dy, droneInk, true)
    if trace and #trace > 1 then
        lcd.drawText(right - 4, top + 5, "Spur 30 s", RIGHT + SMLSIZE + droneInk)
    end

    local attribution = level.span and scene.detail and not missing and "OpenStreetMap / GeoNames"
        or not level.span and not missing and "Natural Earth" or nil
    if drone then
        lcd.drawText(8, 208, "FUNKE", SMLSIZE + (live and radioInk or muted))
        lcd.drawText(59, 208, "DROHNE", SMLSIZE + droneInk)
        lcd.drawText(128, 208, "ENT BEIDE", SMLSIZE + muted)
        lcd.drawText(right, 207, relative(drone) or "Warte auf Senderfix", RIGHT + SMLSIZE + ink)
        lcd.drawText(8, 226, string.format("%.6f  %.6f", drone.lat, drone.lon), SMLSIZE + muted)
        if attribution then lcd.drawText(right, 226, attribution, RIGHT + SMLSIZE + muted) end
    else
        if level.span then
            lcd.drawText(8, 208, code and string.format("PLZ ca. %05d", code) or "Suchraster", BOLD + ink)
        else
            lcd.drawText(8, 211, "Kein Drohnen-GPS", SMLSIZE + muted)
        end
        if position then
            lcd.drawText(right, 211, string.format("%.5f   %.5f", position.lat, position.lon), RIGHT + SMLSIZE + muted)
        end
        if attribution then lcd.drawText(8, 226, attribution, SMLSIZE + muted) end
    end
    if missing and center then
        lcd.drawText(right - 4, bottom - 18, "Ohne Kartendaten", RIGHT + SMLSIZE + muted)
    end
end

return M
