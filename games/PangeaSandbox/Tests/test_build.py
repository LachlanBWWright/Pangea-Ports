from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
import build


class BuildTests(unittest.TestCase):
    def test_fresh_dependencies_ignore_environment_installation(self):
        with tempfile.TemporaryDirectory() as temporary:
            arguments = ["build.py", "--dependencies", "--fresh-dependencies", "--configure", "--build-dir", temporary]
            with patch.object(sys, "argv", arguments), patch.dict("os.environ", {"SDL3_DIR": "/unrelated/SDL3"}):
                with patch.object(build, "sdl_source", return_value=Path(temporary) / "source") as source, patch.object(build, "run"):
                    build.main()
            source.assert_called_once_with(build.PORTS, Path(temporary).resolve(), prefer_local=False)

    def test_dependency_and_engine_use_matching_configuration(self):
        for configuration in ("Debug", "Release", "RelWithDebInfo"):
            with self.subTest(configuration=configuration), tempfile.TemporaryDirectory() as temporary:
                arguments = ["build.py", "--dependencies", "--configure", "--build", "--test",
                             "--configuration", configuration, "--build-dir", temporary, "--jobs", "2"]
                with patch.object(sys, "argv", arguments), patch.dict("os.environ", {}, clear=True):
                    with patch.object(build, "sdl_source", return_value=Path(temporary) / "source"), patch.object(build, "run") as run:
                        build.main()
                commands = [list(map(str, call.args[0])) for call in run.call_args_list]
                configured = [command for command in commands if "-S" in command]
                self.assertEqual(len(configured), 2)
                for command in configured:
                    self.assertIn(f"-DCMAKE_BUILD_TYPE={configuration}", command)
                    self.assertIn("-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded$<$<CONFIG:Debug>:Debug>", command)
                for command in commands:
                    if "--build" in command or "--install" in command:
                        self.assertEqual(command[command.index("--config") + 1], configuration)
                self.assertEqual(commands[-1][-3:], ["-C", configuration, "--output-on-failure"])


if __name__ == "__main__":
    unittest.main()
