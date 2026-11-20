local M = {}

function M.rgb555(bytes, width, height, offset, alphaBit)
    offset = offset or 0
    if width % 1 ~= 0 or height % 1 ~= 0 or width < 1 or height < 1 or width > 4096 or height > 4096 or offset < 0 or offset % 1 ~= 0 or offset + width * height * 2 > #bytes then
        return nil, "RGB555 texture dimensions or byte range are invalid"
    end
    local rows = {}
    for y = 0, height - 1 do
        local row = {}
        for x = 0, width - 1 do
            local pixel = string.unpack(">I2", bytes, offset + (y * width + x) * 2 + 1)
            row[x + 1] = string.char(math.floor(((pixel >> 10) & 31) * 255 / 31), math.floor(((pixel >> 5) & 31) * 255 / 31), math.floor((pixel & 31) * 255 / 31), alphaBit and (pixel & 0x8000 == 0 and 0 or 255) or 255)
        end
        rows[y + 1] = table.concat(row)
    end
    return {width = width, height = height, bytes = table.concat(rows)}
end

-- Okumura LZSS used by terrain data forks; output size is explicit and bounded.
function M.lzss(bytes, expectedSize)
    if expectedSize % 1 ~= 0 or expectedSize < 0 or expectedSize > 16 * 1024 * 1024 then return nil, "LZSS output size must be bounded to 16 MiB" end
    local ring, output, cursor, flags, head = {}, {}, 1, 0, 4078
    for index = 0, 4077 do ring[index] = 32 end
    while cursor <= #bytes do
        flags = flags >> 1
        if flags & 256 == 0 then flags = bytes:byte(cursor) | 0xff00; cursor = cursor + 1 end
        if cursor > #bytes then return nil, "Truncated LZSS token" end
        if flags & 1 ~= 0 then
            local value = bytes:byte(cursor); cursor = cursor + 1
            if #output >= expectedSize then return nil, "LZSS output exceeds declared size" end
            output[#output + 1] = string.char(value); ring[head] = value; head = (head + 1) & 4095
        else
            if cursor + 1 > #bytes then return nil, "Truncated LZSS match" end
            local low, high = bytes:byte(cursor, cursor + 1); cursor = cursor + 2
            local source, count = low | ((high & 0xf0) << 4), (high & 15) + 3
            if #output + count > expectedSize then return nil, "LZSS output exceeds declared size" end
            for index = 0, count - 1 do
                local value = ring[(source + index) & 4095]
                if value == nil then return nil, "LZSS match reads uninitialized ring memory" end
                output[#output + 1] = string.char(value); ring[head] = value; head = (head + 1) & 4095
            end
        end
    end
    if #output ~= expectedSize then return nil, "LZSS output does not match declared size" end
    return table.concat(output)
end

function M.chunks(bytes, count)
    if count % 1 ~= 0 or count < 0 or count > 65536 then return nil, "Invalid texture chunk count" end
    local chunks, cursor = {}, 1
    for index = 1, count do
        if cursor + 3 > #bytes then return nil, "Texture chunk header is truncated" end
        local size = string.unpack(">I4", bytes, cursor); cursor = cursor + 4
        if size > #bytes - cursor + 1 then return nil, "Texture chunk payload is truncated" end
        chunks[index] = {offset = cursor, length = size}; cursor = cursor + size
    end
    if cursor ~= #bytes + 1 then return nil, "Unexpected bytes after texture chunks" end
    return chunks
end

function M.lzssTexture(bytes, chunk, width, height)
    if width < 1 or height < 1 or width > 4096 or height > 4096 or width % 1 ~= 0 or height % 1 ~= 0 then return nil, "Invalid texture size" end
    local decoded, err = M.lzss(bytes:sub(chunk.offset, chunk.offset + chunk.length - 1), width * height * 2)
    if not decoded then return nil, err end
    return M.rgb555(decoded, width, height)
end

function M.quickTimeImage(bytes, chunk)
    local payload = bytes:sub(chunk.offset, chunk.offset + chunk.length - 1)
    if #payload < 4 then return nil, "QuickTime image description is truncated" end
    local offset = string.unpack(">I4", payload)
    if offset < 4 or offset >= #payload then return nil, "QuickTime image payload offset is invalid" end
    -- Pass these encoded image bytes to engine.textureBytes; use flipped V coordinates for Nanosaur 2.
    return payload:sub(offset + 1)
end

return M
