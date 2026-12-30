"""Synthetic filesystem tests for migrate_sd_saves.py (no emulator data needed)."""
import contextlib
import io
import pathlib
import tempfile
import unittest

from migrate_sd_saves import copy_archives


class MigrationTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = pathlib.Path(self.temp.name)
        self.source = self.root / "source"
        self.destination = self.root / "destination"
        self.source.mkdir()
        self.destination.mkdir()
        self.identity = pathlib.Path("Nintendo 3DS") / ("0" * 32) / ("1" * 32)
        self.title = self.identity / "title" / "00040000" / "00012345"
        self.save = self.title / "data"
        self.extra = self.identity / "extdata" / "00000000" / "000123AB"
        self.put(self.source, self.save / "00000001" / "main", b"save")
        self.put(self.source, self.save / "00000001.metadata", b"metadata")
        self.put(self.source, self.extra / "user" / "data", b"extdata")
        (self.source / self.extra / "boss").mkdir()
        self.put(self.source, self.extra / "metadata", b"extdata metadata")
        self.put(self.source, self.extra / "icon", b"icon")
        self.put(self.source, self.title / "content" / "00000000.app", b"title")

    @staticmethod
    def put(root, relative, content):
        path = root / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(content)

    def migrate(self, apply):
        with contextlib.redirect_stdout(io.StringIO()):
            copy_archives(self.source, self.destination, apply)

    def test_dry_run_leaves_destination_empty(self):
        self.migrate(False)
        self.assertEqual(list(self.destination.iterdir()), [])

    def test_copy_only_save_archives_and_repeated_run(self):
        self.migrate(True)
        self.assertEqual((self.destination / self.save / "00000001" / "main").read_bytes(), b"save")
        self.assertEqual((self.destination / self.save / "00000001.metadata").read_bytes(),
                         b"metadata")
        self.assertEqual((self.destination / self.extra / "icon").read_bytes(), b"icon")
        self.assertTrue((self.destination / self.extra / "boss").is_dir())
        self.assertFalse((self.destination / self.title / "content").exists())
        self.assertTrue((self.source / self.save / "00000001" / "main").exists())
        self.migrate(True)

    def test_conflict_does_not_publish_other_archive(self):
        self.put(self.destination, self.save / "00000001" / "main", b"different")
        with self.assertRaisesRegex(ValueError, "conflicting archive"):
            self.migrate(True)
        self.assertFalse((self.destination / self.extra).exists())
        self.assertEqual((self.destination / self.save / "00000001" / "main").read_bytes(),
                         b"different")

    def test_nested_destination_rejected(self):
        self.destination = self.source / "nested"
        self.destination.mkdir()
        with self.assertRaisesRegex(ValueError, "non-nested"):
            self.migrate(True)

    def test_symlink_rejected(self):
        link = self.source / self.save / "link"
        try:
            link.symlink_to(self.source / self.title / "content", target_is_directory=True)
        except (OSError, NotImplementedError):
            self.skipTest("Symlink creation not available")
        with self.assertRaisesRegex(ValueError, "link/reparse point"):
            self.migrate(True)
        self.assertEqual(list(self.destination.iterdir()), [])


if __name__ == "__main__":
    unittest.main()
