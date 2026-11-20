-- Format decoding only. Item types, fence styles and water behaviour belong to the package.
local M = {}
local engine = require("engine")
local profiles = {
    bugdom = {header = ">i4i4i4i4i4i4fff i4i4", item = ">I2I2I2BBBBI2"},
    ottomatic = {header = ">I4i4i4i4i4i4fff i4i4i4i4i4", item = ">I4I4I2BBBBI2"},
    cromagrally = {header = ">I4i4i4i4i4i4fff i4i4i4i4i4", item = ">I4I4I2BBBBI2"},
    bugdom2 = {header = ">I4I4I4I4fff I4I4I4I4I4", item = ">I4I4I2BBBBI2", compact = true},
    nanosaur2 = {header = ">I4I4I4I4fff I4I4I4I4I4", item = ">I4I4I2BBBBI2", compact = true},
    billyfrontier = {header = ">I4I4I4I4fff I4I4I4I4I4", item = ">I4I4I2BBBBI2", compact = true},
}
local commonHeader = {"version", "numItems", "mapWidth", "mapHeight", "tileSize", "minY", "maxY", "numSplines", "numFences", "numUniqueSupertiles", "numWaterPatches", "numCheckpoints"}
local extendedHeader = {"version", "numItems", "mapWidth", "mapHeight", "numTilePages", "numTiles", "tileSize", "minY", "maxY", "numSplines", "numFences", "numUniqueSupertiles", "numWaterPatches", "numCheckpoints"}
local definitions = {
    Atrb = {">I2BB", {"flags", "p0", "p1"}},
    Fenc = {">I2i2I4i2i2i2i2", {"type", "numNubs", "reservedPointer", "top", "left", "bottom", "right"}},
    FnNb = {">i4i4", {"x", "z"}},
    Spln = {">i2xxI4i4I4i2xxI4i2i2i2i2", {"numNubs", "reservedNubs", "numPoints", "reservedPoints", "numItems", "reservedItems", "top", "left", "bottom", "right"}},
    SpNb = {">ff", {"x", "z"}}, SpPt = {">ff", {"x", "z"}},
    SpIt = {">fI2BBBBI2", {"placement", "type", "p0", "p1", "p2", "p3", "flags"}},
    Path = {">BBBBi2xxI4i4I4i2i2i2i2", {"flags", "p0", "p1", "p2", "numNubs", "reservedNubs", "numPoints", "reservedPoints", "top", "left", "bottom", "right"}},
    PaPt = {">ff", {"x", "z"}},
    CkPt = {">I2I2ffff", {"unused", "infoBits", "x1", "x2", "z1", "z2"}},
}

local function finite(value)
    return value == value and value > -math.huge and value < math.huge
end

local function records(bytes, format, names)
    local size = string.packsize(format)
    if #bytes % size ~= 0 then return nil, "Resource length is not a multiple of its record size" end
    local result = {}
    for offset = 1, #bytes, size do
        local values = {string.unpack(format, bytes, offset)}
        local record = names and {} or values[1]
        for index = 1, #values - 1 do
            if not finite(values[index]) then return nil, "Resource contains a non-finite number" end
            if names then record[names[index]] = values[index] end
        end
        result[#result + 1] = record
    end
    return result
end

local function water(bytes)
    if #bytes % 836 ~= 0 then return nil, "Liquid resource records must contain 836 bytes" end
    local result = {}
    for offset = 1, #bytes, 836 do
        local kind, flags, height, count, reserved = string.unpack(">I2xxI4i4i2xxi4", bytes, offset)
        if count < 0 or count > 100 then return nil, "Liquid polygon nub count exceeds 100" end
        local record = {type = kind, flags = flags, height = height, reserved = reserved, nubs = {}, allNubs = {}}
        for index = 1, 100 do
            local x, z = string.unpack(">ff", bytes, offset + 20 + (index - 1) * 8)
            if not finite(x) or not finite(z) then return nil, "Liquid coordinates must be finite" end
            record.allNubs[index] = {x = x, z = z}
            if index <= count then record.nubs[index] = record.allNubs[index] end
        end
        record.hotSpotX, record.hotSpotZ, record.top, record.left, record.bottom, record.right = string.unpack(">ffi2i2i2i2", bytes, offset + 820)
        result[#result + 1] = record
    end
    return result
end

local function calculateSplits(heights, width, depth)
    local result, stride = {}, width + 1
    for row = 0, depth - 1 do
        for col = 0, width - 1 do
            local a = row * stride + col + 1
            local y0, y1, y2, y3 = heights[a], heights[a + 1], heights[a + stride + 1], heights[a + stride]
            result[#result + 1] = (y0 == y1 and y0 == y2 and y0 == y3) and 0 or (math.abs(y0 - y2) < math.abs(y1 - y3) and 0 or 1)
        end
    end
    return result
end

local function attach(world)
    function world:terrain(layerId, chunkSize, cells)
        local layer = self.layers[layerId or 1000]
        if not layer or not layer.heights then return nil, "Requested terrain layer has no heights" end
        local splits = {}
        for index, value in ipairs(layer.splits) do splits[index] = value == 0 and 0 or 1 end
        return {samplesX = self.header.mapWidth + 1, samplesZ = self.header.mapHeight + 1,
            sizeX = self.header.mapWidth * self.worldTileSize, sizeZ = self.header.mapHeight * self.worldTileSize,
            chunkSize = chunkSize or self.worldTileSize * 8, cellsPerChunk = cells or 8,
            heights = layer.heights, splits = splits}
    end
    return world
end

function M.decode(resources, profileName, options)
    local profile = profiles[profileName]
    if not profile then return nil, "Unknown terrain format profile" end
    local world = {resources = resources, byType = {}, decoded = {}, layers = {}}
    for _, resource in ipairs(resources) do
        if resource.attributes & 1 ~= 0 then return nil, "Compressed resource requires decompression before terrain decoding" end
        world.byType[resource.type] = world.byType[resource.type] or {}
        if world.byType[resource.type][resource.id] then return nil, "Duplicate resource type and ID" end
        world.byType[resource.type][resource.id] = resource
    end
    local header = world.byType.Hedr and world.byType.Hedr[1000]
    local headerSize = string.packsize(profile.header)
    if not header or #header.bytes < headerSize then return nil, "Terrain header is missing or truncated" end
    local names = profile.compact and commonHeader or extendedHeader
    local decoded, err = records(header.bytes:sub(1, headerSize), profile.header, names)
    if not decoded then return nil, err end
    world.header = decoded[1]
    if profileName == "cromagrally" then world.header.numPaths = world.header.numWaterPatches; world.header.numWaterPatches = nil end
    local width, depth = world.header.mapWidth, world.header.mapHeight
    if width < 1 or width > 1024 or depth < 1 or depth > 1024 or world.header.tileSize <= 0 then return nil, "Invalid terrain dimensions" end
    world.worldTileSize = options and options.tileSize or world.header.tileSize
    if not finite(world.worldTileSize) or world.worldTileSize <= 0 then return nil, "World tile size must be positive and finite" end
    local scale = world.worldTileSize / world.header.tileSize
    for _, resource in ipairs(resources) do
        local definition = definitions[resource.type]
        if resource.type == "Itms" then definition = {profile.item, {"x", "z", "type", "p0", "p1", "p2", "p3", "flags"}} end
        if resource.type == "STgd" then definition = profile.compact and {">i2", {"superTileId"}} or {">BBI2", {"padding", "isEmpty", "superTileId"}} end
        local format = resource.type == "YCrd" and ">f" or (resource.type == "Layr" or resource.type == "Vcol") and ">I2" or resource.type == "Splt" and ">B" or resource.type == "Xlat" and ">i2"
        local values
        if definition then values, err = records(resource.bytes, definition[1], definition[2])
        elseif format then values, err = records(resource.bytes, format)
        elseif resource.type == "Liqd" then values, err = water(resource.bytes) end
        if err then return nil, resource.type .. ": " .. err end
        if values then
            world.decoded[resource.type] = world.decoded[resource.type] or {}
            world.decoded[resource.type][resource.id] = values
        end
        if resource.type == "YCrd" or resource.type == "Layr" or resource.type == "Vcol" or resource.type == "Splt" then
            local layer = world.layers[resource.id] or {}
            world.layers[resource.id] = layer
            local field = ({YCrd = "heights", Layr = "tiles", Vcol = "colors", Splt = "splits"})[resource.type]
            layer[field] = values
        end
    end
    for _, layer in pairs(world.layers) do
        if layer.heights then
            if #layer.heights ~= (width + 1) * (depth + 1) then return nil, "Height count disagrees with terrain dimensions" end
            for index, value in ipairs(layer.heights) do layer.heights[index] = value * scale end
            layer.splits = layer.splits or calculateSplits(layer.heights, width, depth)
        end
        if layer.tiles and #layer.tiles ~= width * depth then return nil, "Tile count disagrees with terrain dimensions" end
        if layer.colors and #layer.colors ~= (width + 1) * (depth + 1) then return nil, "Vertex color count disagrees with terrain dimensions" end
        if layer.splits and #layer.splits ~= width * depth then return nil, "Split count disagrees with terrain dimensions" end
    end
    world.items = world.decoded.Itms and world.decoded.Itms[1000] or {}
    world.fences = world.decoded.Fenc and world.decoded.Fenc[1000] or {}
    world.splines = world.decoded.Spln and world.decoded.Spln[1000] or {}
    world.paths = world.decoded.Path and world.decoded.Path[1000] or {}
    world.water = world.decoded.Liqd and world.decoded.Liqd[1000] or {}
    return attach(world)
end

function M.load(path, profile, options)
    if profile == "nanosaur1" then
        local loaded = engine.worldBytes(path)
        if not loaded.ok then return nil, loaded.message end
        return require("world.nanosaur").decode(loaded.bytes, options)
    end
    local loaded = engine.worldResources(path)
    if not loaded.ok then return nil, loaded.message end
    return M.decode(loaded.resources, profile, options)
end

return M
