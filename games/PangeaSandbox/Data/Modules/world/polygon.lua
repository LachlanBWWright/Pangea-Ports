local M = {}
local function cross(a, b, c)
    return (b.x - a.x) * (c.z - a.z) - (b.z - a.z) * (c.x - a.x)
end
local function onSegment(a, b, p)
    return cross(a, b, p) == 0 and p.x >= math.min(a.x, b.x) and p.x <= math.max(a.x, b.x)
        and p.z >= math.min(a.z, b.z) and p.z <= math.max(a.z, b.z)
end
local function intersects(a, b, c, d)
    local x, y, z, w = cross(a, b, c), cross(a, b, d), cross(c, d, a), cross(c, d, b)
    return (x * y < 0 and z * w < 0) or onSegment(a, b, c) or onSegment(a, b, d) or onSegment(c, d, a) or onSegment(c, d, b)
end
function M.triangulate(points)
    local count = #points
    if count < 3 or count > 1024 then return nil, "Polygon requires 3..1024 points" end
    local area = 0
    for i, a in ipairs(points) do
        local b = points[i % count + 1]
        if a.x == b.x and a.z == b.z then return nil, "Polygon has duplicate consecutive vertices" end
        area = area + a.x * b.z - b.x * a.z
        for j = i + 1, count do
            if j ~= i + 1 and not (i == 1 and j == count) and intersects(a, b, points[j], points[j % count + 1]) then
                return nil, "Polygon edges intersect"
            end
        end
    end
    if area == 0 then return nil, "Polygon has zero area" end
    local remaining, indices = {}, {}
    for i = 1, count do remaining[i] = area > 0 and i or count - i + 1 end
    while #remaining > 3 do
        local clipped = false
        for i, bIndex in ipairs(remaining) do
            local aIndex, cIndex = remaining[(i - 2) % #remaining + 1], remaining[i % #remaining + 1]
            local a, b, c, blocked = points[aIndex], points[bIndex], points[cIndex], false
            if cross(a, b, c) > 0 then
                for _, index in ipairs(remaining) do
                    local p = points[index]
                    if index ~= aIndex and index ~= bIndex and index ~= cIndex and cross(a, b, p) >= 0 and cross(b, c, p) >= 0 and cross(c, a, p) >= 0 then blocked = true; break end
                end
                if not blocked then
                    indices[#indices + 1], indices[#indices + 2], indices[#indices + 3] = aIndex, cIndex, bIndex
                    table.remove(remaining, i); clipped = true; break
                end
            end
        end
        if not clipped then return nil, "Polygon cannot be triangulated without degenerate triangles" end
    end
    indices[#indices + 1], indices[#indices + 2], indices[#indices + 3] = remaining[1], remaining[3], remaining[2]
    return indices
end
return M
