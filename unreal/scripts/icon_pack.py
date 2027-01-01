"""Packs the item icons icon_build.py drew into CalyxProfileIcons.inl. Same Python, from unreal/: scripts/icon_pack.py

Each picture is 128 px BGRA, six bits a channel, predicted per plane from its left and upper
neighbours, deflated and written as base64 text in short pieces that MSVC accepts."""
import base64, os, struct, zlib
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.normpath(os.path.join(HERE, "../Calyx/Source/Calyx/CalyxProfileIcons.inl"))
RENDERS = os.path.join(HERE, "../assets/icons/renders")
NAMES = "ReedCrown ForgeVisor WeaverCoat FoundryCuirass CopperGuards BullGauntlets ReedGaiters FurnaceGreaves ReedCharm HoundMantle ArcSpear HunterBow ShockMaul PulseStaff MenderStaff FocusCoil FrostCoil TearCoil MendingCoil HealingSalve Sunleaf Shards Salvage".split()
SIDE = 128

def read(path):
    data = open(path, "rb").read(); at = 8; idat = b""
    while at < len(data):
        n, kind = struct.unpack(">I4s", data[at:at + 8]); body = data[at + 8:at + 8 + n]; at += 12 + n
        if kind == b"IHDR": w, h, depth, colour = struct.unpack(">IIBB", body[:10]); assert depth == 8 and colour == 6
        if kind == b"IDAT": idat += body
    raw = np.frombuffer(zlib.decompress(idat), np.uint8).reshape(h, 1 + w * 4)
    assert (raw[1:, 0] == 2).all() and raw[0, 0] in (0, 2)
    return np.cumsum(raw[:, 1:], axis=0, dtype=np.uint8).reshape(h, w, 4)

def shrink(rgba):
    k = rgba.shape[0] // SIDE
    p = rgba.astype(np.float64); a = p[..., 3:] / 255
    rgb = (p[..., :3] * a).reshape(SIDE, k, SIDE, k, 3).mean((1, 3)); a = a.reshape(SIDE, k, SIDE, k, 1).mean((1, 3))
    rgb = np.where(a > 1e-4, rgb / np.maximum(a, 1e-4), 0); known = a[..., 0] > .02
    for _ in range(4):  # bleed colour outward, so filtering never picks up black
        total = np.zeros_like(rgb); count = np.zeros(known.shape)
        for shift in ((0, 1), (0, -1), (1, 0), (-1, 0)):
            near = np.roll(known, shift, (0, 1)); total += np.roll(rgb, shift, (0, 1)) * near[..., None]; count += near
        fresh = ~known & (count > 0); rgb[fresh] = total[fresh] / count[fresh][:, None]; known |= fresh
    rgb[~known] = 0
    return np.concatenate([rgb[..., ::-1], a * 255], -1)

text = ["// Item pictures for the character sheet, rendered from the game's own meshes by scripts/icon_build.py",
        "// and packed by scripts/icon_pack.py. Generated: do not edit by hand.", "",
        "namespace CalyxProfileUI", "{",
        "struct FPackedIcon { const TCHAR* Name; int32 Packed; const ANSICHAR* Data; };",
        "static constexpr int32 PackedIconSide = %d;" % SIDE, "static const FPackedIcon PackedIcons[] =", "{"]
total = 0
for name in NAMES:
    q = np.round(shrink(read(os.path.join(RENDERS, name + ".png"))) / 255 * 63).astype(int).transpose(2, 0, 1)
    left = np.pad(q, ((0, 0), (0, 0), (1, 0)))[:, :, :-1]; up = np.pad(q, ((0, 0), (1, 0), (0, 0)))[:, :-1]
    data = zlib.compress(((q - ((left + up) >> 1)) & 255).astype(np.uint8).tobytes(), 9)
    b64 = base64.b64encode(data).decode(); assert len(b64) < 60000, name
    total += len(b64)
    text.append('\t{ TEXT("%s"), %d,' % (name, len(data))); text += ['\t\t"%s"' % b64[i:i + 160] for i in range(0, len(b64), 160)]
    text[-1] += " },"
text += ["};", "}", ""]
open(OUT, "w", newline="\n").write("\n".join(text))
print(total, "characters")
