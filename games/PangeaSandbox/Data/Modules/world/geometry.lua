local polygon = require("world.polygon")
local M = {}
local function append(list, values)
    for _, value in ipairs(values) do list[#list + 1] = value end
end

-- Each call produces one bounded patch. The package chooses atlases/materials and residency.
function M.terrain(world, layerId, options)
    options = options or {}
    local layer, width, depth = world.layers[layerId or 1000], world.header.mapWidth, world.header.mapHeight
    if not layer or not layer.heights then return nil, "Terrain layer has no height samples" end
    local col, row = options.col or 0, options.row or 0
    local columns, rows = options.columns or math.min(8, width - col), options.rows or math.min(8, depth - row)
    if col % 1 ~= 0 or row % 1 ~= 0 or columns % 1 ~= 0 or rows % 1 ~= 0 or col < 0 or row < 0 or columns < 1 or rows < 1 or columns > 128 or rows > 128 or col + columns > width or row + rows > depth then
        return nil, "Terrain patch is outside the layer or exceeds 128 cells per axis"
    end
    local mesh = {vertices = {}, indices = {}, materials = options.materials or {{r = 1, g = 1, b = 1, a = 1}}}
    local direction, tileSize = options.ceiling and -1 or 1, world.worldTileSize
    for z = row, row + rows do
        for x = col, col + columns do
            local index = z * (width + 1) + x + 1
            local left, right = math.max(0, x - 1), math.min(width, x + 1)
            local back, front = math.max(0, z - 1), math.min(depth, z + 1)
            local nx = -(layer.heights[z * (width + 1) + right + 1] - layer.heights[z * (width + 1) + left + 1]) / ((right - left) * tileSize)
            local nz = -(layer.heights[front * (width + 1) + x + 1] - layer.heights[back * (width + 1) + x + 1]) / ((front - back) * tileSize)
            local length = math.sqrt(nx * nx + 1 + nz * nz)
            local color = layer.colors and layer.colors[index] or 0x7fff
            mesh.vertices[#mesh.vertices + 1] = {x = x * tileSize, y = layer.heights[index], z = z * tileSize,
                nx = nx / length * direction, ny = direction / length, nz = nz / length * direction,
                u = (x - col) / columns, v = (z - row) / rows,
                r = ((color >> 10) & 31) / 31, g = ((color >> 5) & 31) / 31, b = (color & 31) / 31, a = 1}
        end
    end
    for z = 0, rows - 1 do
        for x = 0, columns - 1 do
            local a = z * (columns + 1) + x + 1
            local b, d, e = a + 1, a + columns + 1, a + columns + 2
            local split = layer.splits[(row + z) * width + col + x + 1]
            local indices = split == 0 and {a, e, b, a, d, e} or {a, d, b, b, d, e}
            if options.ceiling then indices[2], indices[3], indices[5], indices[6] = indices[3], indices[2], indices[6], indices[5] end
            append(mesh.indices, indices)
        end
    end
    return mesh
end

function M.water(points, height, options)
    options = options or {}
    local indices, err = polygon.triangulate(points)
    if not indices then return nil, err end
    local mesh = {vertices = {}, indices = indices, materials = options.materials or {{r = 1, g = 1, b = 1, a = 1, blend = "alpha", depthWrite = false}}}
    local scale = options.uvScale or 1
    if scale <= 0 or scale ~= scale then return nil, "Water UV scale must be positive" end
    for _, p in ipairs(points) do mesh.vertices[#mesh.vertices + 1] = {x = p.x, y = height, z = p.z, nx = 0, ny = 1, nz = 0, u = p.x / scale, v = p.z / scale} end
    return mesh
end

function M.fence(points, options)
    options = options or {}
    if #points < 2 or #points > 1024 then return nil, "Fence requires 2..1024 nubs with explicit bottom/top heights" end
    local mesh = {vertices = {}, indices = {}, materials = options.materials or {{r = 1, g = 1, b = 1, a = 1}}}
    local distance, uvScale = 0, options.uvScale or 1
    if uvScale <= 0 or uvScale ~= uvScale then return nil, "Fence UV scale must be positive" end
    for i = 1, #points - 1 do
        local a, b = points[i], points[i + 1]
        if not a.bottom or not a.top or not b.bottom or not b.top then return nil, "Fence nubs require bottom and top heights" end
        local dx, dz = b.x - a.x, b.z - a.z
        local length = math.sqrt(dx * dx + dz * dz)
        if length == 0 then return nil, "Fence has duplicate consecutive nubs" end
        local first = #mesh.vertices + 1
        for _, v in ipairs({{a, a.bottom, distance, 1}, {a, a.top, distance, 0}, {b, b.bottom, distance + length, 1}, {b, b.top, distance + length, 0}}) do
            mesh.vertices[#mesh.vertices + 1] = {x = v[1].x, y = v[2], z = v[1].z, nx = -dz / length, ny = 0, nz = dx / length, u = v[3] / uvScale, v = v[4]}
        end
        append(mesh.indices, {first, first + 1, first + 2, first + 2, first + 1, first + 3})
        distance = distance + length
    end
    return mesh
end
return M
