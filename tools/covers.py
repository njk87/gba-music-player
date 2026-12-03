"""Build album art from the same verified English Emerald cart as the music."""
import struct

COVERS = ("rayquaza", "charizard")


def lz(cart, address):
    if cart[address] != 0x10:
        raise ValueError("Invalid GBA graphics header")
    size = int.from_bytes(cart[address+1:address+4], "little")
    at = address + 4
    out = bytearray()
    while len(out) < size:
        flags = cart[at]
        at += 1
        for bit in reversed(range(8)):
            if len(out) >= size:
                break
            if flags & (1 << bit):
                a, b = cart[at:at+2]
                at += 2
                distance = ((a & 15) << 8) + b + 1
                for _ in range((a >> 4) + 3):
                    out.append(out[-distance])
            else:
                out.append(cart[at])
                at += 1
    return out[:size]


def tile_pixel(tiledata, tile, x, y):
    return (tiledata[tile*32 + y*4 + x//2] >> (4*(x%2))) & 15


def sprite(tiledata, width, height):
    return [[tile_pixel(tiledata, (y//8)*(width//8)+x//8, x%8, y%8)
             for x in range(width)] for y in range(height)]


def fit(frames, size, canvas):
    # Share the crop across poses so wing and tail motion keeps a steady origin.
    points = [(x, y) for frame in frames for y, row in enumerate(frame)
              for x, value in enumerate(row) if value]
    x0, x1 = min(x for x, _ in points), max(x for x, _ in points)+1
    y0, y1 = min(y for _, y in points), max(y for _, y in points)+1
    scale = min(size[0]/(x1-x0), size[1]/(y1-y0))
    w, h = max(1, round((x1-x0)*scale)), max(1, round((y1-y0)*scale))
    result = []
    for src in frames:
        dst = [bytearray(canvas) for _ in range(canvas)]
        for y in range(h):
            for x in range(w):
                dst[(canvas-h)//2+y][(canvas-w)//2+x] = src[
                    y0+(2*y+1)*(y1-y0)//(2*h)][x0+(2*x+1)*(x1-x0)//(2*w)]
        result.append(dst)
    return result


def pack_tiles(pixels):
    out = bytearray()
    for ty in range(0, len(pixels), 8):
        for tx in range(0, len(pixels[0]), 8):
            for row in pixels[ty:ty+8]:
                for x in range(tx, tx+8, 2):
                    out.append(row[x] | row[x+1] << 4)
    return out


def rgb15(hexcolor):
    rgb = int(hexcolor, 16)
    return (rgb >> 19) | ((rgb >> 11 & 31) << 5) | ((rgb >> 3 & 31) << 10)


def coiled_rayquaza(cart):
    bodies = lz(cart, 0xda98fc)
    tails = lz(cart, 0xdaa5a4)
    frames = []
    # The Emerald cutscene places the tail center 48px right and 16px down
    # from the body center. Assemble both objects before scaling the poses.
    for pose in (2, 3):
        body = sprite(bodies[pose*2048:(pose+1)*2048], 64, 64)
        tail = sprite(tails[pose*512:(pose+1)*512], 32, 32)
        frame = [bytearray(96) for _ in range(64)]
        for y, row in enumerate(body):
            frame[y][:64] = bytes(row)
        for y, row in enumerate(tail):
            frame[32+y][64:] = bytes(row)
        frames.append(frame)
    return frames, lz(cart, 0xdaa87c)


def make_cover(cart, name):
    fire = name == "charizard"
    if fire:
        raw = lz(cart, 0xb02368)
        poses = [sprite(raw[i:i+2048], 64, 64) for i in (0,2048)]
        hero_pal = lz(cart, 0xc337f8)
        shiny_pal = lz(cart, 0xc33c3c)
        icon_shades = {6: 12, 7: 11, 8: 3, 9: 5, 12: 4}
        icon_at = 0xc33c64
    else:
        poses, hero_pal = coiled_rayquaza(cart)
        shiny_pal = lz(cart, 0xd38644)
        icon_shades = {4: 2, 5: 4, 6: 5, 13: 8}
        icon_at = 0xd3866c
    heroes = fit(poses, (64,46), 64)
    icon = fit([sprite(cart[icon_at:icon_at+512], 32, 32)], (23,23), 24)[0]
    pointers = struct.unpack_from("<440I", cart, 0x57bca8)
    species = pointers.index(0x08000000+icon_at)
    pal_at = 0xdde1f8 + 32*cart[0x57c388+species]
    icon_pal = cart[pal_at:pal_at+32]
    # Party icons share palettes across species. Match their body and detail
    # colors to the corresponding entries in the species' shiny battle palette.
    shiny_icon = bytearray(icon_pal)
    for dest, src in icon_shades.items():
        shiny_icon[dest*2:dest*2+2] = shiny_pal[src*2:src*2+2]
    # Keep the order in sync with Cover in player.h.
    return (icon_pal + shiny_icon + hero_pal + shiny_pal + pack_tiles(icon)
            + b"".join(pack_tiles(pose) for pose in heroes))
