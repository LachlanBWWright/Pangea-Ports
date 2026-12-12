"""Run shipped WASM games and assert that their gameplay renderer keeps drawing."""
from __future__ import annotations

import functools
import io
import os
import re
import tempfile
import threading
import time
import unittest
from collections import deque
from contextlib import ExitStack, contextmanager
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

from scripts import ports
from tests.browser_diagnostics import save_browser_failure

LAUNCH_QUERIES = {
    "BillyFrontier-Android": "level=0",
    "Bugdom-android": "level=0",
    "Bugdom2-Android": "level=0",
    "CroMagRally-Android": "track=1",
    "MightyMike-Android": "level=0:1",
    "Nanosaur-android": "level=0",
    "Nanosaur2-Android": "level=0",
    "OttoMatic-Android": "level=0",
}
WIREFRAME_PORTS = {"BillyFrontier-Android", "Bugdom-android", "Bugdom2-Android",
                   "CroMagRally-Android", "Nanosaur2-Android", "OttoMatic-Android"}
FENCE_ROUNDTRIP_PORTS = (WIREFRAME_PORTS - {"OttoMatic-Android"}) | {"Nanosaur-android"}
LEVEL_ASSETS = {
    "BillyFrontier-Android": (
        "town_duel.ter", "town_shootout.ter", "town_duel.ter", "town_stampede.ter",
        "town_duel.ter", "town_duel.ter", "swamp_duel.ter", "swamp_shootout.ter",
        "swamp_duel.ter", "swamp_stampede.ter", "swamp_duel.ter", "swamp_duel.ter",
    ),
    "Bugdom-android": (
        "Training.ter", "Lawn.ter", "Pond.ter", "Beach.ter", "Flight.ter",
        "BeeHive.ter", "QueenBee.ter", "Night.ter", "AntHill.ter", "AntKing.ter",
    ),
    "Bugdom2-Android": (
        "Level1_Garden.ter", "Level2_SideWalk.ter", "Level3_DogHair.ter", "Plumbing.tun",
        "Level5_Playroom.ter", "Level6_Closet.ter", "Gutter.tun", "Level8_Garbage.ter",
        "Level9_Balsa.ter", "Level10_Park.ter",
    ),
    "CroMagRally-Android": (
        "StoneAge_Desert.ter", "StoneAge_Jungle.ter", "StoneAge_Ice.ter", "BronzeAge_Crete.ter",
        "BronzeAge_China.ter", "BronzeAge_Egypt.ter", "IronAge_Europe.ter",
        "IronAge_Scandinavia.ter", "IronAge_Atlantis.ter", "Battle_StoneHenge.ter",
        "Battle_Aztec.ter", "Battle_Coliseum.ter", "Battle_Maze.ter", "Battle_Celtic.ter",
        "Battle_TarPits.ter", "Battle_Spiral.ter", "Battle_Ramps.ter",
    ),
    "Nanosaur-android": ("Level1.ter",),
    "Nanosaur2-Android": (
        "level1.ter", "level2.ter", "level3.ter", "race1.ter", "race2.ter",
        "battle1.ter", "battle2.ter", "flag1.ter", "flag2.ter",
    ),
    "OttoMatic-Android": (
        "EarthFarm.ter", "BlobWorld.ter", "BlobBoss.ter", "Apocalypse.ter", "Cloud.ter",
        "Jungle.ter", "JungleBoss.ter", "FireIce.ter", "Saucer.ter", "BrainBoss.ter",
    ),
}
OTHER_LEVELS = {
    name: [f"level={i}" for i in range(1, len(assets))]
    for name, assets in LEVEL_ASSETS.items()
}
OTHER_LEVELS["CroMagRally-Android"] = [
    f"track={i}" for i in range(2, len(LEVEL_ASSETS["CroMagRally-Android"]) + 1)
]
OTHER_LEVELS["MightyMike-Android"] = [
    f"level={world}:{area}" for world in range(5) for area in range(3) if (world, area) != (0, 1)
]
GL_FAILURE = re.compile(r"INVALID_(ENUM|VALUE|OPERATION|FRAMEBUFFER_OPERATION)|"
                        r"GL_OUT_OF_MEMORY|fatal alert|aborted\(", re.IGNORECASE)
SCRIPT_SETUP_FAILURE = re.compile(
    r"scripting (?:native item registration|(?:level|track|area) config load) failed",
    re.IGNORECASE,
)
TIMEOUT = 40_000


class GameHandler(SimpleHTTPRequestHandler):
    def end_headers(self):
        self.send_header("Cross-Origin-Opener-Policy", "same-origin")
        self.send_header("Cross-Origin-Embedder-Policy", "require-corp")
        super().end_headers()

    def log_message(self, *_args):
        pass


class GameplayBrowserTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        selected = os.environ.get("PANGEA_TEST_GAME")
        cls.names = [selected] if selected else list(LAUNCH_QUERIES)
        if set(LAUNCH_QUERIES) != set(ports.PORTS_BY_NAME):
            raise AssertionError("Every port must define a gameplay launch query")
        from playwright.sync_api import sync_playwright

        stack = ExitStack()
        cls.addClassCleanup(stack.close)
        root = Path(stack.enter_context(tempfile.TemporaryDirectory()))
        cls.entrypoints = {}
        for name in cls.names:
            port = ports.PORTS_BY_NAME[name]
            local_build = os.environ.get("PANGEA_TEST_BUILD_DIR")
            if local_build:
                if not selected:
                    raise ValueError("PANGEA_TEST_BUILD_DIR requires PANGEA_TEST_GAME")
                directory = root / name
                directory.mkdir()
                for source in Path(local_build).resolve().iterdir():
                    if source.suffix in {".html", ".js", ".wasm", ".data"}:
                        (directory / source.name).symlink_to(source)
                entrypoint = port["wasm_entrypoint"]
                if name == "MightyMike-Android":
                    (directory / entrypoint).symlink_to(ports.ROOT / port["path"] / "docs/index.html")
            else:
                ports._stage_wasm(port, root / name)
                entrypoint = port.get("site_launch_path") or port["wasm_entrypoint"]
            if not (root / name / entrypoint).is_file():
                raise AssertionError(f"{name}: missing built game entrypoint {entrypoint}")
            cls.entrypoints[name] = entrypoint

        server = stack.enter_context(ThreadingHTTPServer(
            ("127.0.0.1", 0), functools.partial(GameHandler, directory=str(root))
        ))
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        stack.callback(thread.join)
        stack.callback(server.shutdown)
        cls.url = f"http://127.0.0.1:{server.server_port}"
        playwright = stack.enter_context(sync_playwright())
        executable = os.environ.get("PANGEA_TEST_CHROMIUM")
        cls.browser = playwright.chromium.launch(
            executable_path=executable, channel=None if executable else "chromium",
            args=["--use-angle=swiftshader", "--enable-unsafe-swiftshader", "--disable-dev-shm-usage"],
        )
        stack.callback(cls.browser.close)

    @contextmanager
    def open_game(self, name, query, frames=30):
        page = self.browser.new_page()
        failures = []
        recent_messages = deque(maxlen=40)
        launch_log = []
        page.on("pageerror", lambda error: failures.append(str(error)))
        page.on("dialog", lambda dialog: (failures.append(dialog.message), dialog.dismiss()))
        def console_message(message):
            recent_messages.append(message.text)
            if GL_FAILURE.search(message.text) or SCRIPT_SETUP_FAILURE.search(message.text):
                failures.append(message.text)
            if "Direct boot: scene=" in message.text:
                launch_log.append(message.text)

        page.on("console", console_message)
        page.on("response", lambda response: failures.append(f"{response.status}: {response.url}")
                if response.status >= 400 and response.url.split("?")[0].endswith((".wasm", ".data", ".js"))
                else None)
        page.add_init_script(path=Path(__file__).with_name("render_probe.js"))
        url = f"{self.url}/{name}/{self.entrypoints[name]}?{query}"
        if name == "MightyMike-Android":
            url += "&deferStart=1"
        try:
            page.goto(url, wait_until="domcontentloaded")
            if name == "MightyMike-Android":
                page.wait_for_function("document.getElementById('status-text').textContent === 'Ready to start'",
                                       timeout=TIMEOUT)
            if name in {"MightyMike-Android", "Bugdom2-Android"}:
                page.locator("#play-btn").click(timeout=TIMEOUT)
            if name == "MightyMike-Android":
                self.advance_mighty_mike_intro(page, failures)
            elif name == "Nanosaur2-Android" and query:
                page.wait_for_function(
                    """() => window.Module?.calledRun === true
                    && (Module.ccall('Nanosaur2_DebugGetGameplayState', 'number', [], []) & 3) === 3""",
                    timeout=2 * TIMEOUT,
                )
            self.wait_frames(page, frames, failures)
            if query and name == "MightyMike-Android":
                world, area = query.removeprefix("level=").split(":")
                self.assertTrue(any(f"Direct boot: scene={world} area={area}" in line
                                    for line in launch_log), f"Mighty Mike launch log: {launch_log}")
            elif query:
                index = int(query.split("=")[1]) - int(name == "CroMagRally-Android")
                expected = LEVEL_ASSETS[name][index].lower()
                opened = page.evaluate("renderProbe.levelFiles")
                files = [Path(path).name.lower().removesuffix(".rsrc") for path in opened]
                self.assertIn(expected, files, f"{name} {query} opened {opened}")
            yield page, failures
            self.assertEqual(page.evaluate("renderProbe.contextLosses"), 0, "WebGL context was lost")
            self.assertFalse(failures, "\n".join(failures))
        except Exception as error:
            save_browser_failure(page, name, query, error, recent_messages)
            raise
        finally:
            page.close()

    def advance_mighty_mike_intro(self, page, failures):
        deadline = time.monotonic() + TIMEOUT / 1000
        page.locator("canvas").focus()
        while time.monotonic() < deadline:
            self.assertFalse(failures, "\n".join(failures))
            if page.evaluate(
                "() => Module.ccall('MikeScript_SelectMapItemForReplacementJS', 'number', [], []) >= 0"
            ):
                return
            page.keyboard.press("Enter", delay=120)
        self.fail(f"Mighty Mike did not load the gameplay map on {page.url}")

    def wait_frames(self, page, frames, failures):
        from playwright.sync_api import TimeoutError as PlaywrightTimeout

        target = page.evaluate("renderProbe.frames") + frames
        deadline = time.monotonic() + TIMEOUT / 1000
        while True:
            self.assertFalse(failures, "\n".join(failures))
            try:
                page.wait_for_function("target => renderProbe.contextLosses || renderProbe.frames >= target",
                                       arg=target, timeout=1000)
                break
            except PlaywrightTimeout:
                if time.monotonic() >= deadline:
                    self.fail(f"Frame counter stalled before {target} on {page.url}")
        self.assertFalse(failures, "\n".join(failures))
        self.assertEqual(page.evaluate("renderProbe.contextLosses"), 0, "WebGL context was lost")

    def press_debug_key(self, page, failures):
        page.keyboard.down("F8")
        try:
            self.wait_frames(page, 2, failures)
        finally:
            page.keyboard.up("F8")
        self.wait_frames(page, 2, failures)

    def assert_wireframe_roundtrip(self, page, failures, name):
        initial_lines = page.evaluate("renderProbe.indexedLines")
        initial_index_queries = page.evaluate("renderProbe.indexBindingQueries")
        for _ in range(4):
            self.press_debug_key(page, failures)
            if page.evaluate("renderProbe.indexedLines") > initial_lines:
                break
        self.assertGreater(page.evaluate("renderProbe.indexedLines"), initial_lines)

        # Bugdom has a texture-free debug mode between wireframe and normal.
        for _ in range(2 if name == "Bugdom-android" else 1):
            self.press_debug_key(page, failures)
        resumed = page.evaluate("({...renderProbe})")
        self.wait_frames(page, 5, failures)
        self.assertEqual(page.evaluate("renderProbe.indexedLines"), resumed["indexedLines"])
        self.assertGreater(page.evaluate("renderProbe.filled"), resumed["filled"])
        self.assertEqual(page.evaluate("renderProbe.indexBindingQueries"), initial_index_queries)

    def test_gameplay_draws_and_transfer_invariants(self):
        from PIL import Image

        for name in self.names:
            with self.subTest(game=name):
                with self.open_game(name, LAUNCH_QUERIES[name]) as (page, failures):
                    if name in FENCE_ROUNDTRIP_PORTS:
                        states = page.evaluate("""() => {
                            const game = window.PangeaGame;
                            const original = game.getFenceCollisions();
                            try {
                                game.setFenceCollisions(false);
                                const disabled = game.getFenceCollisions();
                                game.setFenceCollisions(true);
                                return [disabled, game.getFenceCollisions()];
                            } finally {
                                game.setFenceCollisions(original);
                            }
                        }""")
                        self.assertEqual(states, [False, True])
                    before = page.evaluate("({...renderProbe})")
                    if name in {"Bugdom-android", "Bugdom2-Android"}:
                        self.wait_frames(page, 20, failures)
                        self.assertEqual(page.evaluate("renderProbe.indexBytes"), before["indexBytes"])
                    page.locator("canvas").focus()
                    page.keyboard.down("ArrowUp")
                    try:
                        self.wait_frames(page, 45, failures)
                    finally:
                        page.keyboard.up("ArrowUp")
                    after = page.evaluate("({...renderProbe})")
                    self.assertGreater(after["draws"], before["draws"])
                    self.assertEqual(after["readbacks"], 0)
                    if name == "Nanosaur-android":
                        self.assertGreater(after["lightingUniformWrites"], 0)
                        self.assertEqual(after["duplicateLightingUniformWrites"], 0)
                    if name in {"BillyFrontier-Android", "CroMagRally-Android", "Nanosaur-android"}:
                        self.assertGreater(after["indexedVAODraws"], before["indexedVAODraws"])
                        self.assertEqual(after["indexBindingQueries"], before["indexBindingQueries"])
                    bounds = page.locator("canvas").bounding_box()
                    self.assertIsNotNone(bounds)
                    rendered = page.screenshot(clip=bounds, timeout=TIMEOUT)
                    with Image.open(io.BytesIO(rendered)) as image:
                        colors = image.convert("RGB").resize((64, 64)).getcolors(4096)
                    self.assertGreater(len(colors), 16, "Gameplay canvas appears blank or flat")
                    if name == "MightyMike-Android":
                        self.assertEqual(after["texturesCreated"], before["texturesCreated"])
                        page.evaluate("document.fullscreenElement ? document.exitFullscreen() : undefined")
                        page.set_viewport_size({"width": 960, "height": 600})
                        self.wait_frames(page, 20, failures)
                    if name in {"Bugdom-android", "Nanosaur-android"}:
                        self.assertGreater(after["packedTerrainUpdates"], 0)
                    if name in WIREFRAME_PORTS:
                        self.assert_wireframe_roundtrip(page, failures, name)

    def test_other_level_starts(self):
        for name in self.names:
            for query in OTHER_LEVELS.get(name, ()):
                with self.subTest(game=name, query=query):
                    with self.open_game(name, query, frames=12) as (page, failures):
                        self.wait_frames(page, 10, failures)

    def test_nanosaur_menu_reaches_gameplay(self):
        name = "Nanosaur-android"
        if name not in self.names:
            self.skipTest("Nanosaur not selected")
        with self.open_game(name, "") as (page, failures):
            self.assertEqual(page.evaluate("renderProbe.packedTerrainUpdates"), 0)
            self.assertGreater(page.evaluate("renderProbe.reflections"), 0)
            page.locator("canvas").click()
            for _ in range(8):
                page.keyboard.press("Enter", delay=180)
                self.wait_frames(page, 25, failures)
                if page.evaluate("renderProbe.packedTerrainUpdates") > 0:
                    break
            self.assertGreater(page.evaluate("renderProbe.packedTerrainUpdates"), 0)
