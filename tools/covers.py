"""Build album art from the same verified English Emerald cart as the music."""
import math
import struct

COVERS = ("rayquaza", "charizard")
WIDTH, HEIGHT = 224, 48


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


def palette(colors):
    return struct.pack("<16H", *(rgb15(c) for c in colors.split()))


def opening_rayquaza(cart):
    tiles = lz(cart, 0xd8ba74)
    layout = struct.unpack("<1024H", lz(cart, 0xd8c16c))
    frame = [bytearray(256) for _ in range(256)]
    for i, entry in enumerate(layout):
        if entry >> 12 != 5:
            continue
        for y in range(8):
            for x in range(8):
                value = tile_pixel(tiles, entry & 1023, 7-x if entry & 1024 else x,
                                   7-y if entry & 2048 else y)
                # The original scene supplies its sky in index 13.
                if value != 13:
                    frame[i//32*8+y][i%32*8+x] = value
    colors = bytearray(cart[0xd85cd0+160:0xd85cd0+192])
    # Light the original silhouette for daylight, retaining the gold markings.
    for index, color in ((1,"183932"), (2,"268258"), (3,"68ba76"), (12,"c65252")):
        struct.pack_into("<H", colors, 2*index, rgb15(color))
    return [frame], colors


def landscape(fire):
    colors = ("000000 422e4c 74405b aa5360 e77f66 f6ac76 ffd99d 975566 714354 "
              "593650 422f46 352a3e c16a69 ffbd68 ffcd86 895265" if fire else
              "000000 235773 31758a 4c96a0 76b8b4 a6d5c7 dcf2d3 73a5ac 4e8791 "
              "3c6f7a 2f5b63 21494f 58928b c5e8cd e6f5cf 82b9b3")
    out = [bytearray(WIDTH) for _ in range(HEIGHT)]
    for x in range(WIDTH):
        far = round(33+3*math.sin(x/18)+3*math.sin(x/31))
        near = round(42+2*math.sin(x/10)+2*math.cos(x/17))
        # A caldera with a split rim, or low islands disappearing into cloud.
        cone = min(43, 16 + abs(x-157)*0.50 + max(0, 4-abs(x-157)*0.7))
        for y in range(HEIGHT):
            v = 1 if y<7 else 2 if y<14 else 3 if y<22 else 4 if y<31 else 5
            if (x-(41 if fire else 183))**2+(y-16)**2 <= (9 if fire else 7)**2:
                v = 6
            if y>=far:
                v = 7
            if fire and y>=cone:
                v = 9 if x<157 else 8
                if abs(x-(155-(y-21)*0.7+2*math.sin(y/2)))<1 and 21<=y<33:
                    v = 13
            if y>=near:
                v = 10
            if y>near+3:
                v = 11
            out[y][x] = v

    def cloud(cx, cy, span):
        # Low, wind-sheared banks with stepped highlights along their tops.
        for dx in range(span):
            crest = round(max(0, 3.8*math.sin(math.pi*dx/span)
                              + 1.8*math.sin(dx*0.24) + math.sin(dx*0.53)))
            for dy in range(crest+2):
                x, y = cx+dx, cy-dy
                if 0<=x<WIDTH and 0<=y<HEIGHT:
                    out[y][x] = (12 if fire else 15) if dy==0 else (5 if fire else 13)
                    if dy==crest+1 and crest>=3:
                        out[y][x] = 6 if fire else 14
    for bank in (((-7,12,39),(69,17,29),(183,9,35)) if fire else
                 ((-12,17,49),(48,10,32),(115,21,40),(183,13,53),(-9,42,81),(94,47,69))):
        cloud(*bank)
    if not fire:
        # Sky Pillar at the horizon.
        for y in range(20,38):
            for x in range(163,171):
                if y<23 and (x-163)%3==1:
                    continue
                out[y][x] = 9 if x<168 else 8
        out[26][166] = out[27][166] = 11
    return out, palette(colors)


def make_cover(cart, name):
    fire = name == "charizard"
    if fire:
        raw = lz(cart, 0xb02368)
        poses = [sprite(raw[i:i+2048], 64, 64) for i in (0,2048)]
        hero_pal = lz(cart, 0xc337f8)
        icon_at = 0xc33c64
    else:
        poses, hero_pal = opening_rayquaza(cart)
        icon_at = 0xd3866c
    heroes = fit(poses, (59,42), 64)
    scene, scene_pal = landscape(fire)
    icon = fit([sprite(cart[icon_at:icon_at+512], 32, 32)], (23,23), 24)[0]
    pointers = struct.unpack_from("<440I", cart, 0x57bca8)
    species = pointers.index(0x08000000+icon_at)
    pal_at = 0xdde1f8 + 32*cart[0x57c388+species]
    # This layout mirrors the variable-length Cover structure in player.h.
    return (scene_pal + cart[pal_at:pal_at+32] + hero_pal + pack_tiles(scene)
            + pack_tiles(icon) + b"".join(pack_tiles(pose) for pose in heroes))
