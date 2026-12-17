#!/usr/bin/env python3
"""FAF's game version must lie in the range the engine supports, before FAF deploys it.

FAF's game version moves with each FAF release: FAForever/fa's mod_info.lua holds it on `develop` and on every
deploy branch. The engine supports the versions SCFA_FAF_GAME_VERSION_OLDEST..SCFA_FAF_GAME_VERSION_LATEST in
src/moho/sim/FafGameVersionNumber.h. A live game on newer game files only logs a warning, but the engine refuses
to play replays of those games, so a FAF release has to be matched by an engine release before or with it.

This check reads each branch's mod_info.lua and fails when one is newer than the latest version the engine supports.
A branch that doesn't exist is reported and skipped.

Usage:
  faf_game_version.py                         the branches below, from GitHub
  faf_game_version.py --file BRANCH=PATH ...  a local mod_info.lua per branch instead (tests, offline)
"""
import argparse
import re
import sys
import urllib.error
import urllib.request
from pathlib import Path

REPOSITORY = "FAForever/fa"
BRANCHES = ("develop", "deploy/fafdevelop", "deploy/fafbeta", "deploy/faf")
HEADER = Path("src/moho/sim/FafGameVersionNumber.h")
RAW_URL = "https://raw.githubusercontent.com/{repository}/{branch}/mod_info.lua"

_DEFINE = re.compile(r"^\s*#\s*define\s+(SCFA_FAF_GAME_VERSION_(?:OLDEST|LATEST))\s+(\d+)\s*$", re.MULTILINE)
_MOD_VERSION = re.compile(r"^\s*version\s*=\s*(\d+)", re.MULTILINE)


def read_supported_range(header_text):
    """(oldest, latest) from FafGameVersionNumber.h's text."""
    values = dict(_DEFINE.findall(header_text))
    try:
        return int(values["SCFA_FAF_GAME_VERSION_OLDEST"]), int(values["SCFA_FAF_GAME_VERSION_LATEST"])
    except KeyError as missing:
        raise ValueError(f"{HEADER} has no #define {missing.args[0]}") from None


def read_mod_version(mod_info_text):
    """The `version = N` of a mod_info.lua, or None when it has none."""
    match = _MOD_VERSION.search(mod_info_text)
    return int(match.group(1)) if match else None


def fetch_mod_info(branch):
    """The branch's mod_info.lua from GitHub, or None when the branch or file doesn't exist."""
    url = RAW_URL.format(repository=REPOSITORY, branch=branch)
    try:
        with urllib.request.urlopen(url, timeout=30) as response:
            return response.read().decode("utf-8", errors="replace")
    except urllib.error.HTTPError as error:
        if error.code == 404:
            return None
        raise


def check(latest, versions):
    """Messages for the branches whose version is newer than `latest`; `versions` maps branch -> version or None."""
    problems = []
    for branch, version in versions.items():
        if version is not None and version > latest:
            problems.append(
                f"FAForever/fa {branch} is at game version {version}; the engine supports up to {latest}. "
                f"Raise SCFA_FAF_GAME_VERSION_LATEST in {HEADER.as_posix()}, add the engine patches FAF released "
                f"with it to the fix table in src/moho/sim/FafGameVersion.cpp, and release before FAF deploys it."
            )
    return problems


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--file", action="append", default=[], metavar="BRANCH=PATH",
                        help="read this branch's mod_info.lua from a local file")
    parser.add_argument("--root", default=".", help="repository root (default: the current folder)")
    args = parser.parse_args(argv)

    oldest, latest = read_supported_range((Path(args.root) / HEADER).read_text(encoding="utf-8"))

    texts = {}
    if args.file:
        for item in args.file:
            branch, _, path = item.partition("=")
            if not path:
                parser.error(f"--file needs BRANCH=PATH, got {item!r}")
            texts[branch] = Path(path).read_text(encoding="utf-8")
    else:
        for branch in BRANCHES:
            texts[branch] = fetch_mod_info(branch)

    versions = {}
    for branch, text in texts.items():
        if text is None:
            print(f"{branch}: no mod_info.lua (branch missing), skipped")
            versions[branch] = None
            continue
        version = read_mod_version(text)
        if version is None:
            print(f"::error::FAForever/fa {branch}: mod_info.lua has no 'version = N' line")
            return 1
        versions[branch] = version
        print(f"{branch}: game version {version}")

    print(f"engine supports game versions {oldest} to {latest}")
    problems = check(latest, versions)
    for problem in problems:
        print(f"::error::{problem}")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
