"""Verify trusted Linux Shipping sample archives outside the build tree."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tarfile
import tempfile


def sha256(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def checkPayload(root):
    content = root / "Content"
    inventory = content / "runtime-files.json"
    expected = json.loads(inventory.read_text())
    actual = {path.relative_to(root).as_posix(): sha256(path)
              for path in root.rglob("*") if path.is_file() and path != inventory}
    if actual != expected:
        raise ValueError(f"{root.name}: runtime-files.json does not match extracted files")
    for name in ("Game.pak", "ThirdPartyLicenses.txt", "Licenses/Star.txt", "Licenses/sdl3.txt", "Licenses/entt.txt"):
        if not (content / name).stat().st_size:
            raise ValueError(f"{root.name}: empty {name}")
    if "sdl3" not in json.loads((content / "dependencies.json").read_text()):
        raise ValueError(f"{root.name}: missing SDL3 dependency")


def verifySample(archive, game, driver):
    print(f"{archive.name} SHA256 {sha256(archive)}", flush=True)
    with tempfile.TemporaryDirectory(prefix="star-shipping-") as directory:
        work = Path(directory)
        root = work / game
        with tarfile.open(archive, "r:gz") as package:
            for member in package:
                if not (member.isfile() or member.isdir()) or Path(member.name).parts[:1] != (game,):
                    raise ValueError(f"Unexpected archive member: {member.name}")
                package.extract(member, work, filter="data")
        checkPayload(root)
        env = os.environ.copy()
        for key in ("LD_LIBRARY_PATH", "LD_PRELOAD", "SDL_VIDEODRIVER"):
            env.pop(key, None)
        env["SDL_VIDEO_DRIVER"] = driver

        def runSample(*args, status=0):
            result = subprocess.run([root / game, *args], cwd=work, env=env, timeout=60,
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
            print(result.stdout, end="", flush=True)
            if result.returncode != status:
                raise RuntimeError(f"{game} {args} exited with {result.returncode}, expected {status}")
            return result.stdout

        runSample("--verify")
        output = runSample("--vulkan", "--frames=12")
        frames = "12 platformer frames" if game == "star-platformer" else "12 frames"
        if "RHI=vulkan " not in output or f"Presented {frames} on " not in output:
            raise RuntimeError(f"{game}: Vulkan presentation failed on {driver}")
        (root / "Content/Game.pak").unlink()
        if "Cannot open sample Pak:" not in runSample("--verify", status=1):
            raise RuntimeError(f"{game}: missing Pak diagnostic not found")
        print(f"{game} passed on {driver}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packages", type=Path)
    parser.add_argument("driver", choices=("wayland", "x11"))
    options = parser.parse_args()
    for sample in ("star-platformer", "star-push-boxes"):
        verifySample(options.packages / f"{sample}.tar.gz", sample, options.driver)
