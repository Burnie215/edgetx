-- V12 Fusion project. Distributed under the GNU GPL version 2. See LICENSE.
-- TNS|Sender GPS|TNE
local navigationChunk = loadScript("/SCRIPTS/TXGPS/navigation.lua")
local navigation = navigationChunk and navigationChunk()
local mapChunk = loadScript("/SCRIPTS/TXGPS/map.lua")
local map = navigation and mapChunk and mapChunk(navigation)
local searchChunk = loadScript("/SCRIPTS/TXGPS/search.lua")
local search = navigation and searchChunk and searchChunk(navigation)
local finderChunk = loadScript("/SCRIPTS/TXGPS/finder.lua")
local finder = finderChunk and finderChunk()
local background = lcd.RGB(22, 21, 17)
local panel = lcd.RGB(35, 33, 25)
local text = lcd.RGB(246, 243, 230)
local muted = lcd.RGB(191, 186, 168)
local accent = lcd.RGB(228, 185, 81)
local green = lcd.RGB(167, 216, 139)
local timeout = 300 -- getTime() ticks of 10 ms
local lastCount, lastPacket
local page, firstRow = 1, 1
local rows = 8
local satelliteData, satelliteReadAt = {}, nil
local columns = {10, 99, 205, 297}
local rule = lcd.RGB(64, 59, 45)
local systems = {[0] = "GPS", "SBAS", "Galileo", "BeiDou", "IMES", "QZSS", "GLONASS", "NavIC"}
local quality = {[0] = "Kein Signal", "Suche", "Erkannt", "Unbrauchbar", "Verfolgt", "Stabil", "Stabil", "Stabil"}
local tabs = {{118, "STATUS", 40}, {176, "SAT", 21}, {215, "KARTE", 34}, {267, "SUCHE", 37}}

local function receipt(gps)
    if not gps or gps.packets == nil then
        return "Nur Fix-Status verfuegbar", gps and gps.fix, false
    end
    if not gps.active then
        lastCount, lastPacket = nil, nil
        return "AUX1 nicht auf GPS", false, false
    end

    local now = getTime()
    if lastCount ~= nil and gps.packets ~= lastCount then lastPacket = now end
    lastCount = gps.packets
    if not lastPacket then return "Warte auf gueltige GPS-Pakete", false, false end
    if now - lastPacket >= timeout then return "GPS-Daten unterbrochen", false, false end
    return "GPS-Daten OK", gps.fix, true
end

local function drawHeader()
    lcd.clear(background)
    lcd.drawFilledRectangle(0, 0, LCD_W, 32, panel)
    lcd.drawText(12, 8, "SENDER GPS", BOLD + text)
    for index, tab in ipairs(tabs) do
        local selected = index == page
        lcd.drawText(tab[1], 9, tab[2], SMLSIZE + (selected and text or muted))
        if selected then lcd.drawFilledRectangle(tab[1], 28, tab[3], 2, accent) end
    end
end

local function drawStatus(gps, status, fix, receiving)
    lcd.drawText(12, 42, status, BOLD + (receiving and green or accent))
    if gps and (receiving or gps.packets == nil) then
        lcd.drawText(12, 63, fix and "Positionsfix" or "Kein Positionsfix", SMLSIZE + muted)
        lcd.drawText(LCD_W - 12, 63, string.format("%d Satelliten", gps.numsat or 0), RIGHT + SMLSIZE + muted)
    end

    lcd.drawFilledRectangle(8, 84, LCD_W - 16, 105, panel)
    lcd.drawText(16, 90, "Breitengrad", SMLSIZE + muted)
    lcd.drawText(16, 107, fix and string.format("%+.6f", gps.lat) or "--", MIDSIZE + text)
    lcd.drawText(16, 142, "Laengengrad", SMLSIZE + muted)
    lcd.drawText(16, 159, fix and string.format("%+.6f", gps.lon) or "--", MIDSIZE + text)

    if gps and gps.packets ~= nil then
        lcd.drawText(12, 201, string.format("Pakete %d", gps.packets), muted)
        lcd.drawText(LCD_W - 12, 201, string.format("Fehler %d", gps.errors), RIGHT + muted)
    end
end

local function compareSatellites(a, b)
    if a.system ~= b.system then return a.system < b.system end
    return a.id < b.id
end

local function satelliteList()
    local now = getTime()
    if not satelliteReadAt or now - satelliteReadAt >= 25 then
        satelliteReadAt = now
        satelliteData = getTxGPSSatellites and getTxGPSSatellites() or {}
        table.sort(satelliteData, compareSatellites)
    end
    return satelliteData
end

local function wheelStep(event)
    if event == EVT_VIRTUAL_NEXT or event == EVT_VIRTUAL_NEXT_REPT then return 1 end
    if event == EVT_VIRTUAL_PREV or event == EVT_VIRTUAL_PREV_REPT then return -1 end
    return 0
end

local function drawSatellites(gps, event)
    if not getTxGPSSatellites then
        lcd.drawText(12, 47, "Satellitendetails ab Fusion R52", text)
        return
    end
    if not gps or not gps.active then
        lcd.drawText(12, 47, "AUX1 auf GPS stellen", accent)
        return
    end
    local list = satelliteList()
    if not list.protocol then
        lcd.drawText(12, 47, "Warte auf Satellitendaten", accent)
        lcd.drawText(12, 69, "UBX NAV-SAT oder NMEA GSV / GSA", SMLSIZE + muted)
        return
    end

    local used, known = 0, 0
    for _, satellite in ipairs(list) do
        if satellite.used ~= nil then known = known + 1 end
        if satellite.used then used = used + 1 end
    end
    local membership = known == 0 and "Fix-Zuordnung offen" or
        string.format("%d%s genutzt", used, known < #list and "+" or "")
    lcd.drawText(10, 38, string.format("%d gemeldet  /  %s", #list, membership), SMLSIZE + text)
    lcd.drawText(309, 38, list.protocol, RIGHT + SMLSIZE + accent)
    local headings = {"GNSS / ID", "SIGNAL dB-Hz", "EMPFANG", "FIX"}
    for i, heading in ipairs(headings) do
        lcd.drawText(columns[i], 57, heading, SMLSIZE + muted)
    end
    lcd.drawFilledRectangle(8, 73, 304, 1, rule)
    local lastFirstRow = math.max(1, #list - rows + 1)
    firstRow = (math.min(firstRow, lastFirstRow) - 1 + wheelStep(event)) % lastFirstRow + 1
    local last = math.min(firstRow + rows - 1, #list)
    for i = firstRow, last do
        local satellite = list[i]
        local y = 77 + (i - firstRow) * 18
        local ink = satellite.used and green or accent
        lcd.drawText(columns[1], y + 1, string.format("%s %02d", systems[satellite.system] or "GNSS", satellite.id), SMLSIZE + text)
        lcd.drawFilledRectangle(columns[2], y + 7, 61, 3, rule)
        if satellite.signal > 0 then
            lcd.drawFilledRectangle(columns[2], y + 7, math.max(1, math.min(61, math.floor(satellite.signal * 61 / 55))), 3, ink)
        end
        lcd.drawText(191, y + 1, satellite.signal > 0 and tostring(satellite.signal) or "--", RIGHT + SMLSIZE + text)
        local state = satellite.quality and quality[satellite.quality] or
            (satellite.signal > 0 and "Empfang" or "Kein Signal")
        lcd.drawText(columns[3], y + 1, state, SMLSIZE + (satellite.signal > 0 and text or muted))
        if satellite.used then
            lcd.drawText(columns[4] + 8, y + 1, "+", SMLSIZE + green)
        elseif satellite.used == false then
            lcd.drawText(columns[4] + 8, y + 1, "-", SMLSIZE + muted)
        else
            lcd.drawText(columns[4] + 8, y + 1, "?", SMLSIZE + muted)
        end
        lcd.drawFilledRectangle(8, y + 16, 304, 1, rule)
    end
    if #list == 0 then lcd.drawText(10, 84, "Keine Satelliten gemeldet", muted) end
    if #list > rows then
        lcd.drawText(309, 224, string.format("%d-%d / %d", firstRow, last, #list), RIGHT + SMLSIZE + muted)
    end
end

local function run(event)
    if event == EVT_VIRTUAL_EXIT then
        if finder then finder.close() end
        return 1
    end
    if event == EVT_VIRTUAL_NEXT_PAGE then
        page = page % #tabs + 1
        satelliteReadAt = nil
    elseif event == EVT_VIRTUAL_PREV_PAGE then
        page = (page - 2) % #tabs + 1
        satelliteReadAt = nil
    end
    if page ~= 4 and search and (event == EVT_VIRTUAL_NEXT_PAGE or event == EVT_VIRTUAL_PREV_PAGE) then
        search.reset()
    end
    local gps = getTxGPS()
    local status, fix, receiving = receipt(gps)
    if map then map.observe(gps, fix) end
    if finder then finder.observe() end
    drawHeader()
    if page == 1 then
        drawStatus(gps, status, fix, receiving)
    elseif page == 2 then
        drawSatellites(gps, event)
    else
        local drone, live, age, trace
        if finder then drone, live, age, trace = finder.target() end
        if page == 3 and map then
            map.draw(wheelStep(event), event == EVT_VIRTUAL_ENTER, drone, live, age, trace)
        elseif page == 4 and search then
            search.draw(gps, fix, drone, live, age)
        else
            lcd.drawText(12, 47, "GPS-Paket unvollstaendig", accent)
            lcd.drawText(12, 69, "Ordner SCRIPTS/TXGPS auf die SD-Karte kopieren", SMLSIZE + muted)
        end
    end
    return 0
end

return {run = run}
