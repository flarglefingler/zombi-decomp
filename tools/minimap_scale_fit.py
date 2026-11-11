"""Fits a screenshot's minimap picture in picture to the Safe House's floor plan: the plan's
scale in pixels per metre, so the retail photos and the engine's renders compare (docs/gameplay/minimap.md 7).

The plan (`LD_Minimap_SafehouseLevelminus1`, floor -1) is rasterised from its mesh, then for each
scale and yaw the best player place is searched (1 m steps) by the correlation of the screenshot's
blue pixels (the plan) with the plan seen from there. The engine's camera shows 4.27 px/m in the
rectangle (50 m above the player, focal 0.885 rad, rectangle 0.28 of a 1280 x 720 frame).

  python tools/minimap_scale_fit.py <Data dir> <screenshot.png> <scales,> <yaws,>

e.g. `... references/reference-photos/safehouse-kitchen.png 3.5,4.27,5.2,7.7 0,40,80`. The yaw is the
plan's rotation on the screen (engine play yaw 130 shows as 40). Prints the correlation per pair
and the best. Needs numpy and PIL; reads game data, writes nothing.
"""

import math
import os
import sys

import numpy as np
from PIL import Image, ImageDraw

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from zombi import geo  # noqa: E402
from zombi.bfz import BfzLibrary  # noqa: E402

PLAN_MESH = 0xADD18B87           # LD_Minimap_SafehouseLevelminus1's mesh
PLAN_POS = (-45.257991790771484, -28.555997848510742)  # its object's place
RES = 0.1                        # metres per raster pixel
BOX = (870, 490, 1230, 690)      # the rectangle in a 1280 x 720 screenshot
STEP = 3                         # screenshot pixels per sample


def plan_raster(lib):
    mesh = geo.parse(lib.read(PLAN_MESH))
    x0, y0 = PLAN_POS[0] - 53.0, PLAN_POS[1] - 27.2
    img = Image.new("L", (int(109 / RES), int(84 / RES)), 0)
    draw = ImageDraw.Draw(img)
    for element in mesh.elements:
        for tri in element.triangles:
            draw.polygon([((mesh.points[i][0] + PLAN_POS[0] - x0) / RES,
                           (mesh.points[i][1] + PLAN_POS[1] - y0) / RES) for i in tri[0]], fill=255)
    return np.array(img)[::-1] > 0, x0, y0


def main():
    data, shot, scales, yaws = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4]
    world, x0, y0 = plan_raster(BfzLibrary(data))
    px = np.array(Image.open(shot).convert("RGB")).astype(int)[BOX[1]:BOX[3], BOX[0]:BOX[2]]
    r, g, b = px[..., 0], px[..., 1], px[..., 2]
    mask = ((b > 30) & (b > r + 14) & (b > g + 8)).astype(np.float32)
    mask[:, 300:] = 0.0  # the floors' indicator and the button
    mask = mask[::STEP, ::STEP]
    h, w = mask.shape
    uu, vv = np.meshgrid((np.arange(w) - w / 2.0) * STEP, (np.arange(h) - h / 2.0) * STEP)
    results = []
    for scale in [float(s) for s in scales.split(",")]:
        for yaw in [float(s) for s in yaws.split(",")]:
            c, s = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))
            dx = (uu * c + vv * s) / scale
            dy = -(-uu * s + vv * c) / scale
            best = (-1.0, 0.0, 0.0)
            for cy in np.arange(-50, 25, 1.0):
                for cx in np.arange(-95, 10, 1.0):
                    col = np.round(((cx - x0) + dx) / RES).astype(int)
                    row = world.shape[0] - 1 - np.round(((cy - y0) + dy) / RES).astype(int)
                    ok = (row >= 0) & (row < world.shape[0]) & (col >= 0) & (col < world.shape[1])
                    plan = np.zeros((h, w), np.float32)
                    plan[ok] = world[row[ok], col[ok]]
                    if plan.std() == 0:
                        continue
                    corr = float(np.corrcoef(plan.ravel(), mask.ravel())[0, 1])
                    if corr > best[0]:
                        best = (corr, cx, cy)
            results.append((best[0], scale, yaw, best[1], best[2]))
            print("scale %.2f yaw %3.0f correlation %.3f at %.0f, %.0f" % (scale, yaw, *best), flush=True)
    results.sort(reverse=True)
    print("best: scale %.2f yaw %.0f correlation %.3f at %.0f, %.0f" % (
        results[0][1], results[0][2], results[0][0], results[0][3], results[0][4]))


if __name__ == "__main__":
    main()
