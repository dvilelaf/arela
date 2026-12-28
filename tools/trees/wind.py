"""unreal/Arela/Scripts/tree.hlsl in Python, for the previews and the tests. Change both."""

import numpy as np


def frac(x):
    return x - np.floor(x)


def smoothstep(a, b, x):
    x = np.clip((x - a) / (b - a), 0, 1)
    return x * x * (3 - 2 * x)


def dot(a, b):
    return (a * b).sum(-1, keepdims=True)


def hashed(p):
    p = frac(p * np.array([0.1031, 0.1030]))
    p = p + dot(p, p[..., ::-1] + 33.33)
    return frac((p[..., :1] + p[..., 1:]) * p[..., :1])


def noise(p):
    i = np.floor(p)
    f = p - i
    f = f * f * (3 - 2 * f)
    x, y = f[..., :1], f[..., 1:]
    low = hashed(i) * (1 - x) + hashed(i + (1, 0)) * x
    high = hashed(i + (0, 1)) * (1 - x) + hashed(i + (1, 1)) * x
    return low * (1 - y) + high * y


def gust(p, travel):
    travel = np.asarray(travel, float)
    g = 0.64 * noise((p - travel) / 74) + 0.36 * noise((p - 1.15 * travel) / 26 + 17.3)
    return smoothstep(0.30, 0.72, g)


def seed(foot):
    return hashed(np.floor(foot * 10))


def force(wind):
    return min(np.hypot(*wind) / 16, 1.3)


def tremble(p, limb, t):
    return 6.2832 * (2.6 + 1.7 * limb) * t + dot(p, np.array([7.1, 5.3, 9.7]))


def bend(p, foot, tall, uv0, uv1, wind, travel, t, detail=1.0):
    own, power = seed(foot), force(wind) * detail
    g = gust(foot + p[..., :2], travel)
    d = np.asarray(wind, float) / max(np.hypot(*wind), 0.01)
    side = np.array([-d[1], d[0]])
    limb, give = uv0[..., :1], uv0[..., 1:]
    flutter, share = uv1[..., :1], uv1[..., 1:]
    beat = 2.1 / np.sqrt(tall) * (0.88 + 0.24 * own)
    a = 6.2832 * (beat * t + own)
    s2 = share**2 * tall * power
    flat = d * s2 * (0.018 + 0.050 * g + 0.020 * (0.35 + g) * np.sin(a))
    flat = flat + side * s2 * 0.012 * (0.35 + g) * np.sin(1.31 * a + 2)
    b = 6.2832 * (beat * (1.7 + limb) * t + limb + own)
    much = give * tall * power * (0.25 + g)
    flat = flat + much * d * (0.55 * g + 0.42 * np.sin(b))
    up = much * (0.40 * np.sin(b + 1.1) - 0.15 * g)
    up = up - dot(flat, flat) / (2 * np.maximum(share * tall, 0.5))
    c = tremble(p, limb, t)
    leaf = 0.075 * flutter * power * (0.15 + g)
    waves = np.concatenate([np.sin(c), np.sin(1.3 * c + 1), np.sin(0.8 * c + 2)], -1)
    return np.concatenate([flat, up], -1) + leaf * waves


def tint(foot):
    own = seed(foot)
    other = frac(own * 7.31)
    patch = noise(foot / 130) * 0.6 + noise(foot / 41 + 5.1) * 0.4
    warm = 0.6 * (other - 0.5) + 0.9 * (patch - 0.5)
    return (0.72 + 0.60 * own) * (1 + warm * np.array([0.30, 0.06, -0.32]))


def shimmer(colour, leaf, pale, p, foot, limb, wind, travel, t, detail=1.0):
    g = gust(foot + p[..., :2], travel) * force(wind)
    spark = 0.5 + 0.5 * np.sin(0.5 * tremble(p, limb, t))
    share = np.clip(leaf * pale * g * (0.42 + (spark**2 - 0.42) * detail), 0, 1)
    light = colour * np.array([1.30, 1.28, 1.42]) + 0.012
    return colour + (light - colour) * share
