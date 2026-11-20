local root = REPOSITORY_ROOT
package.path = root .. "/games/pangea-ports/games/PangeaSandbox/Data/Modules/?.lua;" .. package.path
local importer = require("world.pangea")
local geometry = require("world.geometry")
local textures = require("world.textures")
for _, path in ipairs(CORPUS or {}) do
    local profile = assert(path:match("games/originals/([^/]+)/Data/"))
    local world, err = importer.load(path, profile)
    assert(world, path .. ": " .. (err or "unknown import failure"))
    assert(#world.items == world.header.numItems, path .. ": item count changed")
    assert(world:terrain())
end
local cases = {
    {"ottomatic", "EarthFarm", 225}, {"bugdom", "AntHill", 160},
    {"bugdom2", "Level1_Garden", 225}, {"nanosaur2", "level1", 225},
    {"billyfrontier", "swamp_shootout", 225}, {"cromagrally", "StoneAge_Desert", 225},
}
for _, case in ipairs(cases) do
    local world, err = importer.load(root .. "/games/originals/" .. case[1] .. "/Data/Terrain/" .. case[2] .. ".ter.rsrc", case[1], {tileSize = case[3]})
    assert(world, err)
    assert(#world.items == world.header.numItems, "Item count was lost")
    assert(#world.resources > 0 and world.byType.Hedr[1000].bytes)
    local terrain = assert(world:terrain())
    assert(#terrain.heights == terrain.samplesX * terrain.samplesZ)
    assert(#terrain.splits == (terrain.samplesX - 1) * (terrain.samplesZ - 1))
    assert(terrain.sizeX == world.header.mapWidth * case[3])
    if case[1] ~= "bugdom" then
        local data = assert(require("engine").worldBytes(root .. "/games/originals/" .. case[1] .. "/Data/Terrain/" .. case[2] .. ".ter").bytes)
        local chunks = assert(textures.chunks(data, world.header.numUniqueSupertiles))
        if case[1] == "nanosaur2" then
            local jpeg = assert(textures.quickTimeImage(data, chunks[1]))
            assert(jpeg:byte(1) == 255 and jpeg:byte(2) == 216)
        else
            local size = case[1] == "billyfrontier" and 256 or 128
            for _, index in ipairs({1, math.max(1, math.floor(#chunks / 2)), #chunks}) do
                local pixels = assert(textures.lzssTexture(data, chunks[index], size, size))
                assert(#pixels.bytes == size * size * 4)
            end
        end
    else
        local pixels = assert(textures.rgb555(world.byType.Timg[1000].bytes, 32, 32))
        assert(#pixels.bytes == 4096)
    end
    if case[1] == "bugdom" then
        assert(world.layers[1001].heights and world.layers[1001].colors and world.layers[1001].tiles)
        assert(world.layers[1000].colors)
        local ceiling = assert(geometry.terrain(world, 1001, {ceiling = true, columns = 8, rows = 8}))
        assert(#ceiling.vertices == 81 and #ceiling.indices == 384 and ceiling.vertices[1].ny < 0)
        assert(ceiling.vertices[1].y == world.layers[1001].heights[1])
    end
    if case[1] == "ottomatic" then
        assert(#world.water == world.header.numWaterPatches and #world.water > 0)
        assert(#world.fences == world.header.numFences and #world.fences > 0)
        assert(world.decoded.SpPt and world.decoded.FnNb)
        local patch = world.water[1]
        local mesh = assert(geometry.water(patch.nubs, patch.height))
        assert(#mesh.indices == (#patch.nubs - 2) * 3)
    end
    if case[1] == "cromagrally" then assert(#world.paths == world.header.numPaths and world.decoded.PaPt) end
    for _, resource in ipairs(world.resources) do
        assert(world.byType[resource.type][resource.id].bytes == resource.bytes)
    end
    print(case[1], #world.resources, #world.items, #terrain.heights)
end
local nanosaur, err = importer.load(root .. "/games/originals/nanosaur/Data/Terrain/Level1.ter", "nanosaur1")
assert(nanosaur, err)
assert(#nanosaur.items == 1641 and nanosaur.header.mapWidth == 270 and nanosaur.header.mapHeight == 355)
assert(nanosaur:pixelHeight(0, 0) == nanosaur.layers[1000].heights[1])
assert(nanosaur.bytes and nanosaur.source and nanosaur.paths and nanosaur.heightMap)
local tileset = assert(require("engine").worldBytes(root .. "/games/originals/nanosaur/Data/Terrain/Level1.trt").bytes)
local count = string.unpack(">I4", tileset)
assert(#tileset == 4 + count * 2048)
assert(#assert(textures.rgb555(tileset, 32, 32, 4)).bytes == 4096)
assert(not require("world.nanosaur").decode(nanosaur.bytes:sub(1, 40)))
assert(not importer.decode({}, "ottomatic"))
assert(not importer.decode({}, "unknown"))
local loaded = require("engine").worldResources(root .. "/games/originals/ottomatic/Data/Terrain/EarthFarm.ter.rsrc")
for _, resource in ipairs(loaded.resources) do
    if resource.type == "YCrd" then resource.bytes = resource.bytes:sub(2); break end
end
assert(not importer.decode(loaded.resources, "ottomatic"), "Truncated heights were silently accepted")
assert(not textures.lzss(string.char(1), 1))
assert(not textures.lzss(string.char(1, 65), 0))
assert(textures.lzss(string.char(1, 65), 1) == "A")
assert(not textures.lzss(string.char(0, 255, 255), 18))
assert(not textures.chunks(string.char(0, 0, 0, 10), 1))
local rgb = assert(textures.rgb555(string.char(124, 0, 3, 224, 0, 31), 3, 1))
assert(rgb.bytes == string.char(255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255))
local concave = {{x = 0, z = 0}, {x = 2, z = 0}, {x = 2, z = 2}, {x = 1, z = 1}, {x = 0, z = 2}}
local mesh = assert(geometry.water(concave, 10))
assert(#mesh.indices == 9)
local area = 0
for i = 1, #mesh.indices, 3 do
    local a, b, c = mesh.vertices[mesh.indices[i]], mesh.vertices[mesh.indices[i + 1]], mesh.vertices[mesh.indices[i + 2]]
    area = area + math.abs((b.x - a.x) * (c.z - a.z) - (b.z - a.z) * (c.x - a.x)) / 2
end
assert(area == 3, "Concave water triangulation changed polygon area")
assert(not geometry.water({{x = 0, z = 0}, {x = 2, z = 2}, {x = 0, z = 2}, {x = 2, z = 0}}, 0))
assert(not geometry.water({{x = 0, z = 0}, {x = 1, z = 0}, {x = 1, z = 0}}, 0))
local fence = assert(geometry.fence({{x = 0, z = 0, bottom = 0, top = 10}, {x = 5, z = 0, bottom = 2, top = 12}, {x = 5, z = 5, bottom = 4, top = 14}}))
assert(#fence.vertices == 8 and #fence.indices == 12 and fence.vertices[8].y == 14)
print("nanosaur1", #nanosaur.items, #nanosaur.layers[1000].heights)
