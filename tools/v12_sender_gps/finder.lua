-- V12 Fusion project. Distributed under the GNU GPL version 2. See LICENSE.
local M = {}
local sampleInterval, discoveryInterval, saveInterval = 20, 500, 1000
local maxPositionDelay = 18 -- telemetry delay is measured in 160 ms ticks
local modelKey, basePath, sources, satsSource
local position, live, receivedAt, generation, savedPosition
local backgroundTrack
local nextSample, nextDiscovery, nextSave = 0, 0, 0

local function valid(point)
    return type(point) == "table" and type(point.lat) == "number" and type(point.lon) == "number"
        and math.abs(point.lat) <= 90 and math.abs(point.lon) <= 180
        and (point.lat ~= 0 or point.lon ~= 0)
end

local function readSlot(path)
    local file = io.open(path, "r")
    if not file then return end
    local data = io.read(file, 100)
    io.close(file)
    if not data then return end
    local seq, utc, lat, lon = string.match(data, "^GPS1 (%d+) (%d+) ([+-]?%d+%.%d+) ([+-]?%d+%.%d+)\n$")
    local point = {lat = tonumber(lat), lon = tonumber(lon), utc = tonumber(utc)}
    if seq and valid(point) then return point, tonumber(seq) end
end

local function useModel(key)
    modelKey, sources, satsSource = key, {}, nil
    position, live, receivedAt, generation, savedPosition = nil, false, nil, 0, nil
    nextDiscovery, nextSave = 0, 0
    basePath = nil
    if not key then return end
    -- Hex encoding keeps SD paths safe. Including the name separates reused model slots.
    basePath = "/SCRIPTS/TXGPS/fix-" .. string.gsub(key, ".", function(char)
        return string.format("%02x", string.byte(char))
    end)
    for slot = 0, 1 do
        local point, seq = readSlot(basePath .. "." .. slot)
        if seq and seq > generation then position, generation = point, seq end
    end
    savedPosition = position
end

local function discover(now)
    sources = {}
    local gps = getFieldInfo("GPS")
    if gps and gps.unit == UNIT_GPS then sources[1] = gps.id end
    for slot = 0, (MAX_SENSORS or 0) - 1 do
        local sensor = model.getSensor(slot)
        if sensor and sensor.unit == UNIT_GPS and sensor.name ~= "" then
            local field = getFieldInfo("telem" .. (slot + 1))
            if field and field.id ~= sources[1] then sources[#sources + 1] = field.id end
        end
    end
    local sats = getFieldInfo("Sats")
    satsSource = sats and sats.id
    nextDiscovery = now + discoveryInterval
end

local function save(now)
    if not basePath or not position or position == savedPosition then return end
    nextSave = now + saveInterval
    -- Alternate files so a partial write leaves the previous complete fix intact.
    local seq = generation + 1
    local path = basePath .. "." .. (seq % 2)
    local file = io.open(path, "w")
    if not file then return end
    local line = string.format("GPS1 %d %d %.7f %.7f\n", seq, position.utc or 0, position.lat, position.lon)
    local written = io.write(file, line)
    io.close(file)
    if written then generation, savedPosition = seq, position end
end

function M.observe()
    local now = getTime()
    if now < nextSample then return end
    nextSample = now + sampleInterval
    local info = model.getInfo()
    local key = info.filename and info.filename ~= "" and info.filename .. "/" .. (info.name or "") or nil
    if key ~= modelKey or not sources then useModel(key) end
    if getModelGPSHistory then
        backgroundTrack = getModelGPSHistory()
        return
    end
    if now >= nextDiscovery then discover(now) end

    local wasLive, fallback = live, nil
    live = false
    for _, source in ipairs(sources) do
        local point, current = getSourceValue(source)
        if valid(point) then
            local enoughSatellites = true
            if satsSource and source == sources[1] then
                local sats = getSourceValue(satsSource)
                enoughSatellites = type(sats) ~= "number" or sats > 0
            end
            if current and enoughSatellites and point.delay and point.delay <= maxPositionDelay then
                receivedAt = now - point.delay * 16
                point.utc = math.max(0, getRtcTime() - math.floor(point.delay * 0.16))
                position, live = point, true
                break
            end
            -- EdgeTX keeps its last telemetry value even if the tool was closed.
            if enoughSatellites and not fallback then fallback = point end
        end
    end
    if not position and fallback then
        position = fallback
        save(now)
    end
    if (live and now >= nextSave) or (wasLive and not live) then save(now) end
end

function M.target()
    if backgroundTrack and #backgroundTrack > 0 then
        return backgroundTrack[#backgroundTrack], backgroundTrack.live, backgroundTrack.age, backgroundTrack
    end
    local age
    if receivedAt then
        age = math.max(0, math.floor((getTime() - receivedAt) / 100))
    elseif position and position.utc and position.utc > 0 then
        local elapsed = getRtcTime() - position.utc
        if elapsed >= 0 then age = elapsed end
    end
    return position, live, age
end

function M.close()
    if not getModelGPSHistory then save(getTime()) end
end

return M
