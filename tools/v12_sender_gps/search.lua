-- V12 Fusion project. Distributed under the GNU GPL version 2. See LICENSE.
local navigation = ...
local M = {}
local text = lcd.RGB(246, 243, 230)
local muted = lcd.RGB(191, 186, 168)
local panel = lcd.RGB(35, 33, 25)
local rule = lcd.RGB(81, 74, 58)
local liveInk = lcd.RGB(239, 195, 86)
local lastInk = lcd.RGB(238, 153, 99)
local courseInk = lcd.RGB(110, 211, 240)
local green = lcd.RGB(167, 216, 139)
local centerX, centerY = 76, 126
local nearDistance = 10
local samples = {}
local lastSample, course, trend

function M.reset()
    samples = {}
    lastSample, course, trend = nil, nil, nil
end

local function updateMotion(sender, distance, droneLive)
    local now = getTime()
    if lastSample and now - lastSample < 100 then return end
    lastSample, course, trend = now, nil, nil
    while #samples > 0 and now - samples[1].time > 900 do table.remove(samples, 1) end
    local recent, comparable
    for _, sample in ipairs(samples) do
        local elapsed = now - sample.time
        if elapsed >= 300 then recent = sample end
        if not comparable and elapsed >= 400 and sample.live == droneLive then comparable = sample end
    end

    -- Require displacement over both windows so GPS drift at rest does not look like a heading.
    if recent and navigation.measure(recent, sender) >= 3 then
        local travelled, bearing = navigation.measure(samples[1], sender)
        if travelled >= 8 then course = bearing end
    end
    if comparable then
        local delta = distance - comparable.distance
        trend = delta <= -6 and -1 or delta >= 6 and 1 or 0
    end
    samples[#samples + 1] = {lat = sender.lat, lon = sender.lon, time = now,
                            distance = distance, live = droneLive}
end

local function round(value) return math.floor(value + 0.5) end

local function point(angle, radius, across)
    local x, y = math.sin(angle), -math.cos(angle)
    return round(centerX + x * radius - y * across), round(centerY + y * radius + x * across)
end

local function drawLine(x, y, tx, ty, color)
    lcd.drawLine(x, y, tx, ty, SOLID, color)
end

local function drawCompass(bearing, color, walkingCourse)
    lcd.drawCircle(centerX, centerY, 59, rule)
    lcd.drawCircle(centerX, centerY, 43, rule)
    for mark = 0, 11 do
        local angle = mark * math.pi / 6
        local x, y = point(angle, 59, 0)
        local tx, ty = point(angle, mark % 3 == 0 and 54 or 56, 0)
        drawLine(x, y, tx, ty, mark == 0 and text or muted)
    end
    lcd.drawText(centerX, 75, "N", CENTER + SMLSIZE + text)
    lcd.drawText(centerX, 166, "S", CENTER + SMLSIZE + muted)
    lcd.drawText(28, 119, "W", CENTER + SMLSIZE + muted)
    lcd.drawText(124, 119, "O", CENTER + SMLSIZE + muted)
    if bearing then
        local angle = math.rad(bearing)
        local tipX, tipY = point(angle, 38, 0)
        for offset = -5, 5 do
            local x, y = point(angle, 15, offset)
            drawLine(x, y, tipX, tipY, color)
        end
        for offset = -2, 2 do
            local x, y = point(angle, 16, offset)
            local tx, ty = point(angle, -20, offset)
            drawLine(x, y, tx, ty, color)
        end
        lcd.drawFilledCircle(centerX, centerY, 4, color)
    else
        lcd.drawCircle(centerX, centerY, 9, color)
        lcd.drawFilledCircle(centerX, centerY, 3, color)
    end
    if walkingCourse then
        local angle = math.rad(walkingCourse)
        local x, y = point(angle, 56, 0)
        lcd.drawFilledCircle(x, y, 4, courseInk)
    end
end

function M.draw(sender, fix, drone, droneLive, age)
    if not drone or not fix then
        M.reset()
    end
    if not drone then
        lcd.drawText(12, 45, "Keine Drohnenposition", BOLD + liveInk)
        lcd.drawText(12, 68, "GPS-Telemetrie des Modells empfangen", SMLSIZE + muted)
        return
    end

    local targetInk = droneLive and liveInk or lastInk
    lcd.drawText(12, 42, droneLive and "DROHNE LIVE" or "LETZTE POSITION", BOLD + targetInk)
    if not droneLive then
        local time = age and "vor " .. navigation.ageText(age) or "Alter unbekannt"
        lcd.drawText(308, 44, time, RIGHT + SMLSIZE + muted)
    end

    lcd.drawFilledRectangle(150, 68, 161, 117, panel)
    if fix then
        local distance, bearing = navigation.measure(sender, drone)
        updateMotion(sender, distance, droneLive)
        local near = distance < nearDistance
        drawCompass(not near and bearing, targetInk, course)
        lcd.drawText(160, 76, "ENTFERNUNG", SMLSIZE + muted)
        lcd.drawText(160, 91, near and "< 10 m" or navigation.distanceText(distance), DBLSIZE + targetInk)
        lcd.drawText(160, 129, near and "Ziel im Nahbereich" or navigation.bearingText(bearing), BOLD + text)
        if trend ~= nil and not near then
            local label = trend < 0 and "Abstand sinkt" or trend > 0 and "Abstand steigt" or "Abstand stabil"
            lcd.drawText(160, 158, label, SMLSIZE + (trend < 0 and green or trend > 0 and lastInk or muted))
        end
        lcd.drawText(centerX, 190, "NORD OBEN", CENTER + SMLSIZE + muted)
        if course then lcd.drawText(160, 190, "LAUFKURS", SMLSIZE + courseInk) end
    else
        drawCompass(nil, rule)
        lcd.drawText(160, 90, "Kein Senderfix", BOLD + muted)
        lcd.drawText(160, 119, "Suche braucht die", SMLSIZE + muted)
        lcd.drawText(160, 136, "Position der Funke", SMLSIZE + muted)
    end
    lcd.drawLine(8, 209, 311, 209, SOLID, rule)
    lcd.drawText(12, 218, "ZIEL", SMLSIZE + muted)
    lcd.drawText(308, 217, string.format("%.6f   %.6f", drone.lat, drone.lon), RIGHT + text)
end

return M
