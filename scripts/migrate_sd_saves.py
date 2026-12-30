#!/usr/bin/env python3
"""Copy Azahar SD save archives between backing roots while Azahar is closed.

Dry-run by default. Never deletes source data, overwrites an archive, or copies
installed content. Python 3.10+; no external dependencies.
"""
import argparse
import hashlib
import pathlib
import re
import shutil
import stat
import sys
import tempfile

ID32 = re.compile(r"[0-9a-fA-F]{32}\Z")
ID8 = re.compile(r"[0-9a-fA-F]{8}\Z")


def kind(path):
    """Classify without following symlinks or Windows reparse points."""
    try:
        info = path.lstat()
    except FileNotFoundError:
        return None
    if stat.S_ISLNK(info.st_mode) or (
        getattr(info, "st_file_attributes", 0)
        & getattr(stat, "FILE_ATTRIBUTE_REPARSE_POINT", 0)
    ):
        raise ValueError(f"Refusing link/reparse point: {path}")
    if stat.S_ISDIR(info.st_mode):
        return "directory"
    if stat.S_ISREG(info.st_mode):
        return "file"
    raise ValueError(f"Unsupported filesystem object: {path}")


def require_directory(path):
    if kind(path) != "directory":
        raise ValueError(f"Expected a directory: {path}")


def hex_dirs(parent, pattern):
    if kind(parent) is None:
        return
    require_directory(parent)
    for entry in sorted(parent.iterdir()):
        if pattern.fullmatch(entry.name):
            require_directory(entry)
            yield entry


def archive_paths(root):
    """Yield whole save units, not individual files or installed title content."""
    nintendo = root / "Nintendo 3DS"
    require_directory(nintendo)
    for id0 in hex_dirs(nintendo, ID32):
        for id1 in hex_dirs(id0, ID32):
            for high in hex_dirs(id1 / "title", ID8):
                for low in hex_dirs(high, ID8):
                    data = low / "data"
                    if kind(data) is not None:
                        require_directory(data)
                        yield data.relative_to(root)
            for high in hex_dirs(id1 / "extdata", ID8):
                for low in hex_dirs(high, ID8):
                    yield low.relative_to(root)


def fingerprint(path):
    """Include every file's SHA-256 and empty directories in comparisons."""
    result = {}
    require_directory(path)

    def visit(directory):
        for entry in sorted(directory.iterdir()):
            relative = entry.relative_to(path).as_posix()
            entry_kind = kind(entry)
            if entry_kind == "directory":
                result[relative] = ("directory",)
                visit(entry)
            elif entry_kind == "file":
                digest = hashlib.sha256()
                with entry.open("rb") as stream:
                    for block in iter(lambda: stream.read(1024 * 1024), b""):
                        digest.update(block)
                result[relative] = ("file", entry.stat().st_size, digest.hexdigest())
            else:
                raise ValueError(f"Entry disappeared during scan: {entry}")

    visit(path)
    return result


def check_destination(root, relative, create_parents=False):
    """Check each existing ancestor before checking or publishing an archive."""
    current = root
    for part in relative.parts[:-1]:
        current /= part
        entry_kind = kind(current)
        if entry_kind is None:
            if not create_parents:
                return None
            current.mkdir()
        elif entry_kind != "directory":
            raise ValueError(f"Destination parent is not a directory: {current}")
    return kind(root / relative)


def copy_archives(source, destination, apply):
    # Resolve root aliases, reject equal or nested roots, and require explicit
    # existing directories. No paths in the payload may be symlinks/junctions.
    source = source.resolve(strict=True)
    destination = destination.resolve(strict=True)
    require_directory(source)
    require_directory(destination)
    if source == destination or source in destination.parents or destination in source.parents:
        raise ValueError("Source and destination must be separate, non-nested roots")

    planned = []
    conflicts = []
    seen = set()
    identical = 0

    # Preflight the entire selection before creating any directory or file.
    for relative in archive_paths(source):
        key = relative.as_posix().casefold()
        if key in seen:
            raise ValueError(f"Case-insensitive archive path collision: {relative}")
        seen.add(key)
        expected = fingerprint(source / relative)
        entry_kind = check_destination(destination, relative)
        if entry_kind is None:
            planned.append((relative, expected))
            print(f"COPY       {relative}")
        elif entry_kind == "directory" and fingerprint(destination / relative) == expected:
            identical += 1
            print(f"IDENTICAL  {relative}")
        else:
            conflicts.append(relative)
            print(f"CONFLICT   {relative}")

    if conflicts:
        raise ValueError(f"{len(conflicts)} conflicting archive(s); nothing copied")
    if not seen:
        print("No SD save archives found; nothing copied.")
        return
    print(f"{len(planned)} to copy; {identical} identical; no conflicts.")
    if not apply:
        print("Dry run only. Close Azahar and rerun with --apply to copy.")
        return
    if not planned:
        return

    # All staged archives are on the destination filesystem. Verify the staged
    # contents against the preflight hashes before publishing whole directories.
    # A failed/interrupted run may leave completed archives, but never deletes
    # source data; reruns skip verified identical destinations.
    with tempfile.TemporaryDirectory(prefix=".azahar-save-migration-", dir=destination) as temp:
        staging = pathlib.Path(temp)
        for index, (relative, expected) in enumerate(planned):
            staged = staging / str(index)
            shutil.copytree(source / relative, staged, symlinks=True)
            if fingerprint(staged) != expected or fingerprint(source / relative) != expected:
                raise ValueError(f"Source changed or staged copy failed verification: {relative}")

        for index, (relative, expected) in enumerate(planned):
            staged = staging / str(index)
            if check_destination(destination, relative, create_parents=True) is not None:
                raise ValueError(f"Destination appeared during migration: {relative}")
            target = destination / relative
            staged.rename(target)
            if fingerprint(target) != expected:
                raise ValueError(f"Published archive failed verification: {relative}")
            print(f"VERIFIED   {relative}")
    print("Migration complete. Source archives retained. Select the destination in Azahar.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=pathlib.Path, help="Current SD save backing root")
    parser.add_argument("destination", type=pathlib.Path, help="New existing save backing root")
    parser.add_argument("--apply", action="store_true", help="Actually copy (Azahar must be closed)")
    args = parser.parse_args()
    try:
        copy_archives(args.source, args.destination, args.apply)
    except (OSError, ValueError) as error:
        print(f"ERROR: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
