-- V12 Fusion project. Distributed under the GNU GPL version 2. See LICENSE.
local M = {}
local directions = {"N", "NO", "O", "SO", "S", "SW", "W", "NW"}

function M.longitudeDelta(delta)
    return (delta + 180) % 360 - 180
end

function M.measure(origin, target)
    local from, to = math.rad(origin.lat), math.rad(target.lat)
    local dLat = to - from
    local dLon = math.rad(M.longitudeDelta(target.lon - origin.lon))
    local a = math.sin(dLat / 2)^2 + math.cos(from) * math.cos(to) * math.sin(dLon / 2)^2
    local distance = 12742000 * math.asin(math.sqrt(math.max(0, math.min(1, a))))
    local bearing = math.deg(math.atan(math.sin(dLon) * math.cos(to),
        math.cos(from) * math.sin(to) - math.sin(from) * math.cos(to) * math.cos(dLon))) % 360
    return distance, bearing
end

function M.distanceText(distance)
    if distance < 1000 then return string.format("%d m", math.floor(distance + 0.5)) end
    return string.format("%.1f km", distance / 1000)
end

function M.bearingText(bearing)
    local sector = math.floor(bearing / 45 + 0.5) % #directions + 1
    return string.format("%03d %s", math.floor(bearing + 0.5) % 360, directions[sector])
end

function M.ageText(age)
    if not age then return "" end
    if age < 60 then return string.format("%d s", age) end
    if age < 3600 then return string.format("%d min", math.floor(age / 60)) end
    if age < 86400 then return string.format("%d h", math.floor(age / 3600)) end
    return string.format("%d d", math.floor(age / 86400))
end

return M
