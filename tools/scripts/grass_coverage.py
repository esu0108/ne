#!/usr/bin/env python3
"""草の輪(ne.terrain_grass)が、画面の上で地面をどれだけ覆うかを CPU で確かめる。

使い方:
    python tools/scripts/grass_coverage.py                    # 輪ごとの葉の数・幅と、距離の帯ごとの覆う割合を表示
    python tools/scripts/grass_coverage.py --image out.png    # 葉だけを描いた絵も書き出す
    python tools/scripts/grass_coverage.py --height 60 --pitch -40

輪の決まり(engine/src/terrain/grass_rings.cpp)と、葉の形(engine/shaders/terrain_grass.hlsl の頂点シェーダー・grass_strand())を
写したもの。定数は engine/shaders/interop/terrain.h から読む。式を変えたら、ここも合わせて直す。
平らな地面で、風の揺れ・突風・色は無い。葉を 4 倍の細かさで塗り、距離(水平)の帯ごとに、葉のある画素の割合を出す。
輪の境目で割合が急に変わらないこと、1 ピクセルより細い葉ばかりになっていないことを見る。

要るもの: numpy、opencv-python
"""
import argparse
import os
import re

import cv2
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
INTEROP = os.path.join(HERE, "..", "..", "engine", "shaders", "interop", "terrain.h")


def read_constants():
    text = open(INTEROP, encoding="utf-8").read()

    def value(name):
        m = re.search(r"static const (?:float|uint) " + name + r" = (-?[0-9.]+)[fu]?;", text)
        if m is None:
            raise SystemExit(f"{name} が interop/terrain.h にありません")
        return float(m.group(1))

    names = ["segments", "ring_overlap", "ring_blades_power", "amount_power", "blade_taper", "strand_fill", "strand_tip", "strand_top_min", "strand_wander"]
    return {n: value("terrain_grass_" + n) for n in names}


C = read_constants()


def blade_width(t):
    return 1 - C["blade_taper"] * t * t


def strand_cover(along, top):
    tip = np.clip((1 - along / top) / C["strand_tip"], 0, 1)
    return np.where(along > top, 0.0, tip * np.minimum(1.0, C["strand_fill"] / np.maximum(along, 1e-3)))


def leaf_vertices(bundle, segments):
    return 3 if bundle else (segments - 1) * 6 + 3


def leaf_shape(bundle, segments):
    if bundle:
        a = (np.arange(128) + 0.5) / 128
        tops = C["strand_top_min"] + (1 - C["strand_top_min"]) * (np.arange(16) + 0.5) / 16
        offs = ((np.arange(8) + 0.5) / 8 - 0.5) * C["strand_wander"]
        A, T, O = np.meshgrid(a, tops, offs, indexing="ij")
        h, c = 0.5 * strand_cover(A, T), 0.5 + O
        return float((A * np.clip(np.minimum(c + h, 1) - np.maximum(c - h, 0), 0, None)).mean())
    w = [blade_width(l / segments) for l in range(segments)]
    return (0.5 * w[-1] + sum(0.5 * (w[l] + w[l + 1]) for l in range(segments - 1))) / segments


def make_rings(look):
    base_segments = int(C["segments"])
    base_vertices = leaf_vertices(False, base_segments)
    rings = []
    for k in range(look["rings"]):
        scale = 2.0**k
        segments = max(base_segments >> k, 1)
        bundle = segments == 1
        blades = max(int(np.floor(look["blades"] * base_vertices / scale ** C["ring_blades_power"] / leaf_vertices(bundle, segments) + 0.5)), 1)
        amount = scale ** C["amount_power"]
        width = look["width"] * amount * scale * scale * (look["blades"] / blades) * (leaf_shape(False, base_segments) / leaf_shape(bundle, segments))
        rings.append(dict(k=k, bundle=bundle, segments=segments, blades=blades, spacing=look["spacing"] * scale, width=width, scale=scale,
                          inner=0.0 if k == 0 else look["radius"] * scale * 0.5, outer=look["radius"] * scale,
                          keep_end=2.0 ** C["amount_power"] if k + 1 < look["rings"] else 1.0))
    return rings


def smoothstep(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def arc(tilt, curve, t):
    end = tilt + curve * t
    return (np.cos(tilt) - np.cos(end)) / curve, (np.sin(end) - np.sin(tilt)) / curve


def leaf_polygons(look, rings, camera_height, pitch, fov, width, height, seed=1):
    """画面の上の葉の多角形(輪ごと)と、画素ごとの水平の距離を返す"""
    rng = np.random.default_rng(seed)
    p = np.radians(pitch)
    forward = np.array([0, np.sin(p), -np.cos(p)])
    right = np.array([1.0, 0, 0])
    up = np.cross(right, forward)
    camera = np.array([0.0, camera_height, 0.0])
    focal = (height / 2) / np.tan(np.radians(fov / 2))

    def project(points):
        d = points - camera
        z = d @ forward
        return np.stack([width / 2 + (d @ right) / z * focal, height / 2 - (d @ up) / z * focal], -1), z

    ys, xs = np.mgrid[0:height, 0:width]
    rays = forward[None, None, :] + ((xs - width / 2) / focal)[..., None] * right + (-(ys - height / 2) / focal)[..., None] * up
    ground_distance = np.where(rays[..., 1] < 0, -camera_height / np.minimum(rays[..., 1], -1e-6) * np.hypot(rays[..., 0], rays[..., 2]), np.inf)

    overlap = C["ring_overlap"]
    max_radius = rings[-1]["outer"]
    polygons = []
    for r in rings:
        reach_max = r["outer"] * (1 + overlap)
        n = int(np.ceil(2 * reach_max / r["spacing"])) + 1
        gx, gz = np.meshgrid(np.arange(n), np.arange(n))
        cx = (-reach_max + gx * r["spacing"]).ravel()
        cz = (-reach_max + gz * r["spacing"]).ravel()
        cx = cx + rng.random(cx.size) * r["spacing"]
        cz = cz + rng.random(cz.size) * r["spacing"]
        reach = np.hypot(cx, cz)
        keep = (rng.random(cx.size) < look["density"]) & (reach >= r["inner"] * (1 - overlap)) & (reach < reach_max)
        presence = 1 - smoothstep(r["outer"] * (1 - overlap), reach_max, reach)
        if r["inner"] > 0:
            presence = presence * smoothstep(r["inner"] * (1 - overlap), r["inner"] * (1 + overlap), reach)
        thin = np.clip((reach - (r["inner"] + r["outer"]) / 2) / (0.5 * (r["outer"] - r["inner"])), 0, 1)
        presence = presence * np.clip((r["keep_end"] ** thin * 1.2 - rng.random(cx.size)) / 0.2, 0, 1)
        keep &= presence > 0.02
        screen, depth = project(np.stack([cx, np.zeros_like(cx), cz], -1))
        keep &= (depth > 1) & (screen[:, 0] > -80) & (screen[:, 0] < width + 80) & (screen[:, 1] > -80) & (screen[:, 1] < height + 80)
        cx, cz, presence = cx[keep], cz[keep], presence[keep]
        distance = np.sqrt(cx * cx + cz * cz + camera_height * camera_height)
        fade = 1 - smoothstep(look["fade"] * max_radius, max_radius, distance)
        blend = smoothstep(2 * look["radius"], 2 * look["radius"] + (max_radius - 2 * look["radius"]) * 0.75, distance)
        clump_height = look["height"] * 0.975 * (0.8 + 0.4 * rng.random(cx.size)) * fade * (1 - 0.3 * blend) * presence
        cx, cz, presence, distance, clump_height = (np.repeat(a, r["blades"]) for a in (cx, cz, presence, distance, clump_height))
        count = cx.size
        h = rng.random((6, count))
        spread = h[0] * 2 * np.pi
        root_x = cx + np.cos(spread) * look["clump_radius"] * r["scale"] * np.sqrt(h[1])
        root_z = cz + np.sin(spread) * look["clump_radius"] * r["scale"] * np.sqrt(h[1])
        length = clump_height * (0.6 + 0.55 * h[2])
        lean_angle = h[4] * 2 * np.pi
        mix = look["lodging"] * 0.85
        lx = np.cos(lean_angle) * (1 - mix) + 0.8 * mix
        lz = np.sin(lean_angle) * (1 - mix) + 0.6 * mix
        norm = np.hypot(lx, lz) + 1e-6
        lx, lz = lx / norm, lz / norm
        tilt = 0.08 + 0.42 * h[5] + look["lodging"] * 0.35
        curve = look["curl"] * (0.6 + 0.8 * h[3]) + look["lodging"] * 0.8
        leaf_width = r["width"] * presence

        def point(t, side):
            a0, a1 = arc(tilt, curve, t)
            return np.stack([root_x + lx * a0 * length - lz * side, np.maximum(a1 * length, 0.02), root_z + lz * a0 * length + lx * side], -1)

        if not r["bundle"]:
            s = r["segments"]
            outline = [point(l / s, -0.5 * leaf_width * blade_width(l / s)) for l in range(s)] + [point(1.0, 0 * leaf_width)] + \
                      [point(l / s, 0.5 * leaf_width * blade_width(l / s)) for l in reversed(range(s))]
            polygons.append((r["k"], np.stack([project(q)[0] for q in outline], 1)))
            continue
        pixel = distance / focal
        strands = np.maximum(np.floor(leaf_width / np.maximum(2 * look["width"], 2 * pixel) + 0.5), 1)
        steps = [0.0, 0.2, 0.45, 0.7, 0.88, 1.0]
        for i in range(int(strands.max())):
            use = strands > i
            if not use.any():
                break
            hs = rng.random((2, count))
            top = C["strand_top_min"] + (1 - C["strand_top_min"]) * hs[0]
            center = (i + 0.5 + (hs[1] - 0.5) * C["strand_wander"]) / strands - 0.5

            def edge(a, sign):
                along = a * top
                half = 0.5 * strand_cover(along, top) / strands
                return point(along, (center + sign * half) * along * leaf_width)

            outline = [edge(a, -1) for a in steps] + [edge(a, 1) for a in reversed(steps[1:-1])]
            polygons.append((r["k"], np.stack([project(q)[0] for q in outline], 1)[use]))
    return polygons, ground_distance


def coverage(look, camera_height=25.0, pitch=-35.0, fov=50.0, width=1288, height=704, supersample=4):
    rings = make_rings(look)
    polygons, ground_distance = leaf_polygons(look, rings, camera_height, pitch, fov, width, height)
    big = np.zeros((height * supersample, width * supersample), np.uint8)
    for _, pts in polygons:
        cv2.fillPoly(big, list(np.round(pts * 16 * supersample).astype(np.int32)), 255, lineType=cv2.LINE_8, shift=4)
    mask = cv2.resize(big, (width, height), interpolation=cv2.INTER_AREA)
    result = []
    for r in rings:
        band = (ground_distance >= r["inner"]) & (ground_distance < r["outer"])
        result.append(float(mask[band].mean() / 255) if band.any() else None)
    return rings, result, mask


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--height", type=float, action="append", help="カメラの高さ(メートル。何度でも。既定は 25 と 60)")
    parser.add_argument("--pitch", type=float, default=-35.0, help="見下ろす角度(度)")
    parser.add_argument("--image", help="葉だけを描いた絵を書き出す(最後の高さ)")
    # 草の設定(test_game の値。ne::terrain::grass_look)
    for name, value in (("leaf-height", 0.85), ("width", 0.03), ("spacing", 0.4), ("blades", 14), ("radius", 16.0), ("rings", 5),
                        ("clump-radius", 0.3), ("curl", 0.7), ("lodging", 0.7), ("density", 0.85), ("fade", 0.7)):
        parser.add_argument("--" + name, type=type(value), default=value)
    args = parser.parse_args()
    look = dict(height=args.leaf_height, width=args.width, spacing=args.spacing, blades=args.blades, radius=args.radius, rings=args.rings,
                clump_radius=args.clump_radius, curl=args.curl, lodging=args.lodging, density=args.density, fade=args.fade)
    print("葉の束が覆う面積 ÷( 幅 × 長さ ): %.3f" % leaf_shape(True, 1))
    mask = None
    for camera_height in args.height or [25.0, 60.0]:
        rings, result, mask = coverage(look, camera_height, args.pitch)
        print("カメラの高さ %g m、見下ろす角度 %g 度" % (camera_height, args.pitch))
        for r, c in zip(rings, result):
            kind = "葉の束" if r["bundle"] else "葉(節 %d)" % r["segments"]
            print("  輪 %d  %4.0f〜%4.0f m  %-8s %3d 枚  幅 %.3f m  覆う割合 %s" % (r["k"], r["inner"], r["outer"], kind, r["blades"], r["width"], "--" if c is None else "%2.0f%%" % (c * 100)))
    if args.image and mask is not None:
        cv2.imwrite(args.image, mask)


if __name__ == "__main__":
    main()
