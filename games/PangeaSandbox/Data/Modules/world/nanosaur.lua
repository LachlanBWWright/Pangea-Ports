local M = {}
local function range(bytes, offset, size)
    return offset >= 0 and size >= 0 and offset <= #bytes and size <= #bytes - offset
end
local function words(bytes, offset, count)
    if not range(bytes, offset, count * 2) then return nil end
    local result = {}
    for index = 1, count do result[index] = string.unpack(">I2", bytes, offset + (index - 1) * 2 + 1) end
    return result
end

function M.decode(bytes, options)
    if #bytes < 40 then return nil, "Nanosaur terrain header is truncated" end
    local textureOffset, heightOffset, pathOffset, itemOffset, reserved0, heightTilesOffset, reserved1, width, depth, attributeOffset, animationOffset = string.unpack(">I4I4I4I4I4I4I4I2I2I4I4", bytes)
    if width < 1 or width > 1024 or depth < 1 or depth > 1024 then return nil, "Invalid Nanosaur terrain dimensions" end
    local tiles, heightMap, paths = words(bytes, textureOffset, width * depth), words(bytes, heightOffset, width * depth), words(bytes, pathOffset, width * depth)
    if not tiles or not heightMap or not paths then return nil, "Nanosaur terrain map is truncated" end
    if not range(bytes, heightTilesOffset, 1024) or not range(bytes, itemOffset, 4) then return nil, "Nanosaur height tiles or item count are truncated" end
    local itemCount = string.unpack(">I4", bytes, itemOffset + 1)
    if itemCount > 65535 or not range(bytes, itemOffset + 4, itemCount * 20) then return nil, "Nanosaur item list is truncated or over budget" end
    local tileSize = options and options.tileSize or 140
    if tileSize ~= tileSize or tileSize <= 0 or tileSize >= math.huge then return nil, "World tile size must be positive and finite" end
    local world = {bytes = bytes, header = {mapWidth = width, mapHeight = depth, tileSize = 32, numItems = itemCount},
        worldTileSize = tileSize, items = {}, layers = {}, paths = paths, fences = {}, splines = {}, water = {},
        source = {textureOffset = textureOffset, heightOffset = heightOffset, pathOffset = pathOffset, itemOffset = itemOffset,
            reserved0 = reserved0, reserved1 = reserved1, heightTilesOffset = heightTilesOffset, attributeOffset = attributeOffset, animationOffset = animationOffset},
        heightMap = heightMap}
    function world:pixelHeight(x, z)
        if x < 0 or z < 0 or x >= width * tileSize or z >= depth * tileSize then return 0 end
        local col, row = math.floor(x / tileSize), math.floor(z / tileSize)
        local tile = heightMap[row * width + col + 1]
        local image = tile & 0xfff
        if image >= 300 or not range(bytes, heightTilesOffset + image * 1024, 1024) then return nil end
        local px = math.floor((x / tileSize - col) * 32)
        local pz = math.floor((z / tileSize - row) * 32)
        if tile & 0x8000 ~= 0 then px = 31 - px end
        if tile & 0x4000 ~= 0 then pz = 31 - pz end
        return bytes:byte(heightTilesOffset + image * 1024 + pz * 32 + px + 1) * 4 * tileSize / 140
    end
    local layer = {heights = {}, tiles = tiles, splits = {}}
    for row = 0, depth do
        for col = 0, width do
            local value = world:pixelHeight(col * tileSize, row * tileSize)
            if not value then return nil, "Nanosaur height map references a nonexistent tile" end
            layer.heights[#layer.heights + 1] = value
        end
    end
    for row = 0, depth - 1 do
        for col = 0, width - 1 do
            local a, stride = row * (width + 1) + col + 1, width + 1
            local y0, y1, y2, y3 = layer.heights[a], layer.heights[a + 1], layer.heights[a + stride + 1], layer.heights[a + stride]
            local path = paths[row * width + col + 1] & 0xfff
            layer.splits[#layer.splits + 1] = path == 41 and 1 or path == 42 and 0 or math.abs(y0 - y2) < math.abs(y1 - y3) and 0 or 1
        end
    end
    for index = 1, itemCount do
        local x, z, kind, p0, p1, p2, p3, flags, reservedA, reservedB = string.unpack(">i2i2i2bbbbI2i4i4", bytes, itemOffset + 5 + (index - 1) * 20)
        world.items[index] = {x = x, z = z, type = kind, p0 = p0, p1 = p1, p2 = p2, p3 = p3, flags = flags, reservedA = reservedA, reservedB = reservedB}
    end
    world.layers[1000] = layer
    function world:terrain(layerId, chunkSize, cells)
        if layerId and layerId ~= 1000 then return nil, "Nanosaur terrain has one height layer" end
        return {samplesX = width + 1, samplesZ = depth + 1, sizeX = width * tileSize, sizeZ = depth * tileSize,
            chunkSize = chunkSize or tileSize * 5, cellsPerChunk = cells or 5, heights = layer.heights, splits = layer.splits}
    end
    return world
end

return M
