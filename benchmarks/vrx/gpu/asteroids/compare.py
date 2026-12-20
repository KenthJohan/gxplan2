"""Check paused X11 client images and sample the projected orbits independently."""

from hashlib import sha256
from math import cos, sin, sqrt
from pathlib import Path
import sys

WIDTH, HEIGHT = 1120, 700


def check_arrows(scene: bytes, overlay: bytes, count: int) -> int:
    changed = set()
    for offset in range(0, len(scene), 4):
        if scene[offset:offset + 4] != overlay[offset:offset + 4]:
            green, red = overlay[offset + 1:offset + 3]
            if green <= max(120, red):
                raise ValueError("A changed pixel is outside the arrow palette")
            changed.add(offset // 4)

    for i in range(count):
        angle = i * 2.3999632
        radius = sqrt(0.06 + 0.76 * ((i * 0.137) % 1))
        x = WIDTH / 2 * (1 + radius * cos(angle))
        y = HEIGHT / 2 * (1 - radius * sin(angle))
        speed = 0.30 / sqrt(radius)
        dx = -WIDTH / 2 * speed * sin(angle) * 0.26
        dy = -HEIGHT / 2 * speed * cos(angle) * 0.26
        if scene[4 * (int(y) * WIDTH + int(x)) + 2] <= 20:
            raise ValueError(f"Missing asteroid {i} of {count}")
        for fraction in (0.0, 0.45, 0.65, 1.0):
            pixel = int(y + dy * fraction) * WIDTH + int(x + dx * fraction)
            # The tip narrows to a point and can miss the nearest pixel center.
            span = range(-2, 3) if fraction == 1 else range(-1, 2)
            if not any(pixel + v * WIDTH + u in changed for v in span for u in span):
                raise ValueError(f"Missing arrow {i} of {count} at {fraction}")
    return len(changed)


def compare(directory: Path) -> None:
    def image(backend: str, step: int) -> bytes:
        data = (directory / f"{backend}-{step:02d}.bgra").read_bytes()
        if len(data) != WIDTH * HEIGHT * 4:
            raise ValueError("Incomplete frame")
        return data

    for step in range(16):
        if image("sdl", step) != image("vulkan", step):
            raise ValueError(f"Different paused images at step {step}")
    for backend in ("sdl", "vulkan"):
        for reference, repeats in ((0, (2, 12, 13, 15)), (1, (11, 14))):
            if any(image(backend, step) != image(backend, reference) for step in repeats):
                raise ValueError(f"{backend} did not restore the 96-asteroid scene")
        if image(backend, 15) == image(backend, 16) or image(backend, 16) != image(backend, 17):
            raise ValueError(f"{backend} resume or pause failed")

    print("population,scene_sha256,overlay_sha256,changed_pixels")
    for n, off, on in ((96, 1, 0), (112, 3, 4), (80, 5, 6), (16, 7, 8), (512, 9, 10)):
        scene, overlay = image("sdl", off), image("sdl", on)
        print(n, sha256(scene).hexdigest(), sha256(overlay).hexdigest(),
              check_arrows(scene, overlay, n), sep=",")


if __name__ == "__main__":
    compare(Path(sys.argv[1]))
