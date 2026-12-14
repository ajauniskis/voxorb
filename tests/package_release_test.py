import contextlib
import io
import os
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from tools import package_release


CLI = Path(package_release.__file__)


class PackageReleaseTest(unittest.TestCase):
    def test_invalid_release_inputs_fail_before_building(self):
        env = os.environ.copy()
        env.pop("IDF_PATH", None)
        with tempfile.TemporaryDirectory() as directory:
            external_key = Path(directory) / "private.pem"
            external_key.touch()
            for version, key, message in (
                ("01.2.3", external_key, "stable MAJOR.MINOR.PATCH"),
                ("1.2.3-rc.1", external_key, "stable MAJOR.MINOR.PATCH"),
                ("1.2.3", CLI, "outside this checkout"),
                ("1.2.3", external_key.with_name("missing.pem"), "existing private key"),
                ("1.2.3", external_key, "activate the pinned ESP-IDF environment first"),
            ):
                with self.subTest(version=version, message=message):
                    stderr = io.StringIO()
                    with (patch.dict(os.environ, env, clear=True),
                          patch.object(sys, "argv", [str(CLI), version, str(key)]),
                          patch.object(package_release, "package") as package,
                          contextlib.redirect_stderr(stderr),
                          self.assertRaises(SystemExit) as result):
                        package_release.main()
                    self.assertEqual(result.exception.code, 2)
                    self.assertIn(message, stderr.getvalue())
                    package.assert_not_called()
