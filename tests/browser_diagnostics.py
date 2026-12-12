"""Preserve failure evidence from a gameplay browser test."""
import os
import re
from pathlib import Path


def save_browser_failure(page, name, query, error, messages):
    destination = os.environ.get("PANGEA_TEST_ARTIFACTS")
    if not destination:
        return
    stem = re.sub(r"[^a-zA-Z0-9_-]+", "-", f"{name}-{query or 'menu'}")
    folder = Path(destination)
    try:
        folder.mkdir(parents=True, exist_ok=True)
        (folder / f"{stem}.txt").write_text(
            "\n".join([page.url, str(error), *messages]) + "\n", encoding="utf-8"
        )
        page.screenshot(path=folder / f"{stem}.png", timeout=3000)
    except Exception as diagnostic_error:
        print(f"Could not save all failure evidence for {stem}: {diagnostic_error}")
