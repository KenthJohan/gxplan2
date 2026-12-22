"""Check paused X11 client images and sample the projected orbits independently."""

from hashlib import sha256
from itertools import product
from math import cos, sin, sqrt
from pathlib import Path
import sys

SIZES = [(1120, 700)] * 16 + [(1280, 600)] * 2 + [(700, 900)] * 2 + [(1120, 700)] * 4


def check_arrows(scene: bytes, overlay: bytes, count: int, width: int, height: int) -> int:
    changed = set()
    for offset in range(0, len(scene), 4):
        if scene[offset:offset + 4] != overlay[offset:offset + 4]:
            green, red = overlay[offset + 1:offset + 3]
            if green <= max(120, red):
                raise ValueError("A changed pixel is outside the arrow palette")
            changed.add(offset // 4)

    half = min(height, width / 1.6) / 2
    for i in range(count):
        angle = i * 2.3999632
        radius = sqrt(0.06 + 0.76 * ((i * 0.137) % 1))
        x = width / 2 + 1.6 * half * radius * cos(angle)
        y = height / 2 - half * radius * sin(angle)
        speed = 0.30 / sqrt(radius)
        dx = -1.6 * half * speed * sin(angle) * 0.26
        dy = -half * speed * cos(angle) * 0.26
        if scene[4 * (int(y) * width + int(x)) + 2] <= 20:
            raise ValueError(f"Missing asteroid {i} of {count}")
        for fraction in (0.0, 0.45, 0.65, 1.0):
            pixel = int(y + dy * fraction) * width + int(x + dx * fraction)
            # The tip narrows to a point and can miss the nearest pixel center.
            span = range(-2, 3) if fraction == 1 else range(-1, 2)
            if not any(pixel + v * width + u in changed for v in span for u in span):
                raise ValueError(f"Missing arrow {i} of {count} at {fraction}")
    return len(changed)


def compare(directory: Path) -> None:
    def image(case: str, step: int) -> bytes:
        data = (directory / f"{case}-{step:02d}.bgra").read_bytes()
        width, height = SIZES[step]
        if len(data) != width * height * 4:
            raise ValueError(f"Incomplete frame {case} {step}")
        return data

    control = "matrix-sdl-0"
    for layout, api, mode in product(("matrix", "compact"), ("sdl", "vulkan"), (0, 1)):
        case = f"{layout}-{api}-{mode}"
        for step in range(22):
            expected, actual = image(control, step), image(case, step)
            if actual != expected:
                differences = sum(a != b for a, b in zip(actual, expected))
                raise ValueError(f"{case} step {step} differs in {differences} bytes")
        if image(case, 21) == image(case, 22) or image(case, 22) != image(case, 23):
            raise ValueError(f"{case} resume or pause failed")

    for reference, repeats in ((0, (2, 12, 13, 15, 21)), (1, (11, 14, 20))):
        if any(image(control, step) != image(control, reference) for step in repeats):
            raise ValueError("Did not restore the 96-asteroid scene")

    print("width,height,population,scene_sha256,overlay_sha256,changed_pixels")
    for n, off, on in ((96, 1, 0), (112, 3, 4), (80, 5, 6), (16, 7, 8),
                       (512, 9, 10), (96, 16, 17), (96, 18, 19)):
        scene, overlay = image(control, off), image(control, on)
        print(*SIZES[off], n, sha256(scene).hexdigest(), sha256(overlay).hexdigest(),
              check_arrows(scene, overlay, n, *SIZES[off]), sep=",")


if __name__ == "__main__":
    compare(Path(sys.argv[1]))
