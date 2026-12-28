"""The colour of the ground seen from above: what the orthophoto shows, sorted into the plants of this
coast and painted again with their own colours; in its shadows, plants where they would grow.

Everything is linear albedo. The patches of 8 to 500 m come from here; ground.hlsl adds what is smaller."""

import build
import numpy as np
from scipy import ndimage

#               dry grass, green grass, gorse, heath, bracken: in April, with some of last year's
PLANTS = {
    "dry": (0.122, 0.112, 0.058),
    "green": (0.066, 0.094, 0.031),
    "gorse": (0.030, 0.048, 0.015),
    "heath": (0.066, 0.043, 0.034),
    "bracken": (0.094, 0.065, 0.032),
}
FLOWERS = (0.170, 0.135, 0.022)  # of the gorse
PHOTO = 0.31  # albedo of the ground over the light it has in the photograph
SHARE = 0.5  # of the photograph in the result, where it is not in shadow
FIELD = 20480  # metres: the noise repeats after this


def cloud(east, north, size, seed):
    """Smooth noise with patches of about the given size in metres, around 0, mostly within 1."""
    cells = int(np.ceil(FIELD / size))
    grid = np.random.default_rng(seed).normal(size=(cells, cells)).astype("f4")
    # Turned, so that the grid does not show.
    turn = 0.4 + seed
    x = (east * np.cos(turn) - north * np.sin(turn)) / size
    y = (east * np.sin(turn) + north * np.cos(turn)) / size
    out = ndimage.map_coordinates(grid, (y, x), order=2, mode="grid-wrap")
    return out.astype("f4") * 1.25


def patches(east, north, seed):
    """Noise at 500, 130, 45 and 14 m, with ragged borders."""
    bend = 0.35
    e = east + bend * 60 * cloud(east, north, 60, seed + 50)
    n = north + bend * 60 * cloud(east, north, 60, seed + 51)
    parts = ((480, 0.55), (130, 0.45), (45, 0.35), (14, 0.2), (6, 0.12))
    return sum(w * cloud(e, n, s, seed + i) for i, (s, w) in enumerate(parts))


def paint(photo, height, slope, shares, shade, east, north, cell):
    """photo: linear, clear and with its water filled. shares: sand, meadow, wood. shade: 1 where the
    photograph is in shadow and says nothing."""
    step = build.smoothstep
    meadow, wood = shares[..., 1], shares[..., 2]
    blur = ndimage.gaussian_filter
    light = photo @ np.array([0.3, 0.6, 0.1], "f4")
    total = photo.sum(-1) + 0.02
    calm = blur(light, 5 / cell)
    green = blur((photo[..., 1] - photo[..., 0]) / total, 5 / cell)
    lit = 1 - shade

    bright = np.clip(np.log2(np.maximum(calm, 0.01) / 0.2), -2, 1.2) * lit
    leafy = np.clip((green - 0.02) / 0.035, -1.2, 1.5) * lit
    # Hollows keep the water; ridges and heights have the wind.
    hollow = np.clip((blur(height, 45 / cell) - height) / 5, -1, 1)
    high = step((height - 180) / 220)
    steep = step((slope - 18) / 20)
    scores = {
        "dry": 0.9 * bright - 0.5 * leafy + 0.35 * high - 0.25 * hollow - 0.35 * steep,
        "green": 0.6 * bright + 0.8 * leafy + 0.25 * hollow - 0.1,
        "gorse": 0.35 - 0.9 * bright + 0.35 * leafy + 0.3 * steep - 0.3 * high,
        "heath": 0.1 - 0.7 * bright - 0.6 * leafy + 0.3 * high - 0.2 * hollow,
        "bracken": -0.2 - 0.3 * bright - 0.3 * leafy + 0.5 * hollow + 0.15 * steep,
    }
    noise = [patches(east, north, 100 * i) for i in range(len(scores))]
    # Where the photograph is dark there is less to go by, and the noise decides.
    much = 0.75 - 0.35 * lit
    scores = np.stack(
        [s + much * n for s, n in zip(scores.values(), noise, strict=True)], -1
    )
    weights = np.exp(3.4 * (scores - scores.max(-1, keepdims=True)))
    weights /= weights.sum(-1, keepdims=True)
    plants = weights @ np.array(list(PLANTS.values()), "f4")
    bloom = cloud(east, north, 6, 900) + 0.9 * cloud(east, north, 80, 901)
    bloom = weights[..., 2] * step((bloom - 0.5) / 1.2) * 0.3 * (1 - meadow)
    plants += bloom[..., None] * (np.array(FLOWERS, "f4") - plants)
    # No two slopes the same: a slow change of light and warmth.
    slow = cloud(east, north, 420, 950)[..., None]
    plants *= 1 + 0.13 * slow * np.array([1.25, 1.0, 0.7], "f4")

    # The photograph itself, with the contrast and the colour that the air took from it.
    around = blur(light, 200 / cell) + 1e-3
    strong = around * (np.maximum(light, 0.01) / around) ** 1.3
    vivid = light[..., None] + 1.4 * (photo - light[..., None])
    real = vivid / np.maximum(light, 0.01)[..., None] * strong[..., None]
    real = np.maximum(real, 0.01) * np.array([0.97, 0.96, 0.74], "f4") * PHOTO
    # Fields: each one its own green, as in the photograph; some ploughed.
    field = real * np.array([0.82, 1.06, 0.66], "f4")
    share = SHARE * lit * (1 - 0.6 * wood)
    out = plants + share[..., None] * (real - plants)
    out += (meadow * lit)[..., None] * (0.85 * field + 0.15 * plants - out)
    floor = np.array([0.050, 0.043, 0.024], "f4")
    out += 0.75 * wood[..., None] * (floor - out)
    return np.clip(out, 0.006, 0.34).astype("f4")
