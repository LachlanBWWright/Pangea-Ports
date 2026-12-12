"""Launch an existing Linux game build into gameplay and check its logs."""
import argparse
import os
import re
import subprocess
import tempfile
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", help="Port directory name")
    parser.add_argument("build", type=Path, help="Directory containing the executable and Data")
    parser.add_argument("--seconds", type=float, default=15)
    args = parser.parse_args()
    title = args.game.rsplit("-", 1)[0]
    executable = args.build.resolve() / title
    command = [str(executable), "--level", "0"]
    if title == "CroMagRally":
        command = [str(executable), "--track", "1"]
    elif title == "MightyMike":
        command[-1] = "0:1"

    with tempfile.TemporaryDirectory() as config:
        env = {
            **os.environ, "XDG_CONFIG_HOME": config, "SDL_VIDEO_DRIVER": "offscreen",
            "SDL_AUDIO_DRIVER": "dummy", "LIBGL_ALWAYS_SOFTWARE": "1",
            "ASAN_OPTIONS": "detect_leaks=0", "UBSAN_OPTIONS": "halt_on_error=1",
        }
        try:
            result = subprocess.run(command, cwd=executable.parent, env=env, timeout=args.seconds,
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        except subprocess.TimeoutExpired as timed_out:
            output = (timed_out.stdout or b"").decode(errors="replace")
            print(output)
            return int("App name:" not in output or bool(re.search(
                r"fatal alert|assertion failed|shader compile error|AddressSanitizer|runtime error:",
                output, re.IGNORECASE,
            )))
        print(result.stdout.decode(errors="replace"))
        print(f"{title} exited unexpectedly with status {result.returncode}")
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
