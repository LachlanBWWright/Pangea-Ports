local M = {}

local function finite(value)
    return type(value) == 'number' and value == value and math.abs(value) <= 10000000
end

local function lines(source)
    if type(source) ~= 'string' or #source > 1048576 or source:find('\0', 1, true) then
        return nil, 'Font metadata must be bounded text without NUL bytes'
    end
    local result = {}
    for row in source:gmatch('[^\r\n]+') do
        if row:find('%S') then result[#result + 1] = row end
    end
    return result
end

local function fields(row, count)
    local result = {}
    for field in row:gmatch('%S+') do
        if #result == count then break end
        local value = tonumber(field)
        if not finite(value) then return nil end
        result[#result + 1] = value
    end
    return #result == count and result or nil
end

local function glyph(row)
    local f = fields(row, 9)
    if not f or f[1] % 1 ~= 0 or f[1] < 0 or f[1] > 0x10ffff or (f[1] >= 0xd800 and f[1] <= 0xdfff) or
        f[2] < 0 or f[3] < 0 or f[4] < 0 or f[5] < 0 or f[8] < 0 then
        return nil
    end
    return {codepoint=f[1], x=f[2], y=f[3], width=f[4], height=f[5], offsetX=f[6], offsetY=f[7], advance=f[8]}
end

local function kerning(source, byCodepoint)
    local rows, err = lines(source)
    if not rows then return nil, err end
    if #rows > 512 then return nil, 'Font kerning exceeds 512 pairs' end
    local result, seen = {}, {}
    for _, row in ipairs(rows) do
        local length = utf8.len(row)
        local third = length and length >= 3 and utf8.offset(row, 3)
        local pair = third and row:sub(1, third - 1)
        local percent = third and row:sub(third):match('^%s*([%+%-]?%d+)%s*$')
        if not pair or not finite(tonumber(percent)) then
            return nil, 'Kerning rows require two UTF-8 characters and integer tracking percent'
        end
        local left, right = utf8.codepoint(pair, 1, -1)
        if seen[pair] then return nil, 'Duplicate font kerning pair' end
        seen[pair] = true
        local previous = byCodepoint[left]
        if previous then
            local amount = previous.advance * (tonumber(percent) * .01 - 1)
            if not finite(amount) then return nil, 'Font kerning amount exceeds its numeric bound' end
            result[#result + 1] = {left=left, right=right, amount=amount}
        end
    end
    return result
end

function M.parse(metrics, tracking, options)
    local rows, err = lines(metrics)
    if not rows then return nil, err end
    local header = rows[1] and fields(rows[1], 2)
    if not header or header[1] % 1 ~= 0 or header[1] < 1 or header[1] > 512 or header[2] <= 0 or #rows ~= header[1] + 1 then
        return nil, 'Font header requires a matching glyph count (1–512) and positive line height'
    end
    if options ~= nil and (type(options) ~= 'table' or (options.monospacedNumbers ~= nil and type(options.monospacedNumbers) ~= 'boolean')) then
        return nil, 'Font options require an optional monospacedNumbers boolean'
    end
    local glyphs, byCodepoint = {}, {}
    for row = 2, #rows do
        local nextGlyph = glyph(rows[row])
        if not nextGlyph or byCodepoint[nextGlyph.codepoint] then return nil, 'Invalid or duplicate font glyph metrics' end
        glyphs[#glyphs + 1] = nextGlyph
        byCodepoint[nextGlyph.codepoint] = nextGlyph
    end
    if options and options.monospacedNumbers and byCodepoint[52] then
        local reference = byCodepoint[52]
        for codepoint = 48, 57 do
            local digit = byCodepoint[codepoint]
            if digit then digit.offsetX = digit.offsetX + (reference.width - digit.width) * .5; digit.advance = reference.advance end
        end
    end
    local pairs = {}
    if tracking ~= nil then
        pairs, err = kerning(tracking, byCodepoint)
        if not pairs then return nil, err end
    end
    return {lineHeight=header[2], glyphs=glyphs, kerning=pairs}
end

function M.load(options)
    if type(options) ~= 'table' or type(options.id) ~= 'string' or type(options.metrics) ~= 'string' or type(options.image) ~= 'string' or
        (options.kerning ~= nil and type(options.kerning) ~= 'string') or (options.alpha ~= nil and type(options.alpha) ~= 'string') then
        return {ok=false, message='Font loading requires id, metrics and image paths, with optional kerning and alpha paths'}
    end
    local engine = require('engine')
    local metrics = engine.worldBytes(options.metrics)
    if not metrics.ok then return metrics end
    local tracking
    if options.kerning then
        local loaded = engine.worldBytes(options.kerning)
        if not loaded.ok then return loaded end
        tracking = loaded.bytes
    end
    local definition, err = M.parse(metrics.bytes, tracking, {monospacedNumbers=options.monospacedNumbers})
    if not definition then return {ok=false, message=err} end
    local image = engine.image(options.image, options.alpha)
    if not image.ok then return image end
    definition.id, definition.image = options.id, image.id
    local loaded = engine.font(definition)
    if not loaded.ok then engine.releaseImage(image.id); return loaded end
    return {ok=true, message='', id=options.id, image=image.id, width=image.width, height=image.height}
end

return M
