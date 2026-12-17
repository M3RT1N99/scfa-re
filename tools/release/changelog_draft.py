"""Drafts a release's changelog for players from the `Player-Note:` lines of the commits since the previous release.

usage: changelog_draft.py [--sha REF] [--tag TAG] [--previous TAG] [--out PATH | --print] [--force]

Without --out or --print it writes tools/release/changelog/<tag>.md, the file a release needs (tools/release/README.md),
for the maintainer to read and edit before the release is started. The tag defaults to the next release number of this
month (YYYY.MM.NNN, counting releases and nightlies as the release workflow does), the previous release to the newest
YYYY.MM.NNN tag REF descends from.

Each note goes under a heading by its commit's type and scope (`perf` -> Speed, `feat(launcher)` -> Launcher, and so on,
in HEADINGS); `Player-Note: none` is left out, as in the release notes (nightly_notes.py). The release workflow uses the
same draft when a release is started with `auto_changelog` and no changelog was committed.
"""

import argparse
import datetime
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
CHANGELOG_DIR = os.path.join(ROOT, "tools", "release", "changelog")

NO_NOTE = {"none", "-", "no", "n/a"}
PLAYER_NOTE_RE = re.compile(r"^\s*Player-Note:[ \t]*(.*)$", re.IGNORECASE)
SUBJECT_RE = re.compile(r"^(?P<type>[a-z]+)(?:\((?P<scope>[^)]*)\))?!?:")
RELEASE_TAG_RE = re.compile(r"^\d{4}\.\d{2}\.\d{3,}$")

# Headings in the order players read them, each with the commit scopes it takes. `perf` commits go to Speed whatever
# their scope; a scope no heading names goes to Other changes.
HEADINGS = (
    ("Speed", ()),
    ("Gameplay", ("sim", "path", "ai", "unit", "units", "lua", "control")),
    ("Interface", ("ui", "input", "touch", "camera", "hotkeys")),
    ("Launcher", ("launcher", "lobby", "online", "client", "matchmaker", "chat")),
    ("Replays", ("replay", "replays", "rejoin")),
    ("Graphics", ("render", "renderer", "graphics", "visual", "water", "shadows", "particles", "text", "fonts")),
    ("Sound", ("audio", "sound")),
    ("Network", ("net", "ice", "network", "server")),
    ("Crash and desync reports", ("diagnostics", "crash", "desync")),
    ("Linux, macOS and Android", ("linux", "macos", "posix", "android", "platform")),
)
OTHER = "Other changes"


def git(*args):
    return subprocess.run(["git", *args], capture_output=True, text=True, encoding="utf-8", check=True,
                          cwd=ROOT).stdout


def previous_release(sha):
    """The newest YYYY.MM.NNN tag (not a nightly) that `sha` descends from, or None."""
    for tag in git("tag", "--merged", sha, "--sort=-creatordate").split():
        if RELEASE_TAG_RE.match(tag):
            return tag
    return None


def next_tag(tags, today=None):
    """This month's next number, counting its releases and nightlies alike, as the release workflow's plan job does."""
    month = (today or datetime.datetime.now(datetime.timezone.utc)).strftime("%Y.%m")
    numbers = [int(m.group(1)) for t in tags for m in [re.fullmatch(re.escape(month) + r"\.(\d+)(?:-nightly)?", t)] if m]
    return "%s.%03d" % (month, max(numbers, default=0) + 1)


def heading_for(subject):
    match = SUBJECT_RE.match(subject)
    if not match:
        return OTHER
    if match.group("type") == "perf":
        return "Speed"
    scopes = [s.strip().lower() for s in (match.group("scope") or "").split(",") if s.strip()]
    for title, names in HEADINGS:
        if any(scope in names for scope in scopes):
            return title
    return OTHER


def notes_by_heading(messages):
    """{heading: [note, ...]} from full commit messages, oldest first; a message's notes go under its subject's
    heading. A note can stand anywhere in a message (a squash merge puts several messages one after another). The
    same note twice (a change and its follow-up) is listed once."""
    grouped, seen = {}, set()
    for message in messages:
        lines = message.strip().splitlines()
        if not lines:
            continue
        heading = heading_for(lines[0])
        for line in lines:
            m = PLAYER_NOTE_RE.match(line)
            note = m.group(1).strip() if m else ""
            if note and note.lower().rstrip(".") not in NO_NOTE and note not in seen:
                seen.add(note)
                grouped.setdefault(heading, []).append(note)
    return grouped


def render(previous, grouped):
    lines = ["## What changed since %s" % previous if previous else "## What changed", ""]
    order = [title for title, _ in HEADINGS] + [OTHER]
    for title in order:
        notes = grouped.get(title)
        if not notes:
            continue
        lines += ["### " + title, ""] + ["- " + note for note in notes] + [""]
    if len(lines) == 2:
        lines += ["No player-facing changes.", ""]
    return "\n".join(lines)


def draft(sha, previous):
    log = git("log", "--no-merges", "--reverse", "--format=%B%x00", "%s..%s" % (previous, sha) if previous else sha)
    return render(previous, notes_by_heading(log.split("\0")))


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--sha", default="origin/master", help="the commit the release builds (default origin/master)")
    parser.add_argument("--tag", help="the release's tag (default: this month's next number)")
    parser.add_argument("--previous", help="the release to list changes since (default: the newest one --sha has)")
    parser.add_argument("--out", help="write here instead of tools/release/changelog/<tag>.md")
    parser.add_argument("--print", action="store_true", help="print the draft instead of writing it")
    parser.add_argument("--force", action="store_true", help="replace an existing changelog file")
    args = parser.parse_args(argv)

    sha = git("rev-parse", args.sha).strip()
    previous = args.previous or previous_release(sha)
    text = draft(sha, previous)
    if args.print:
        sys.stdout.write(text)
        return 0
    tag = args.tag or next_tag(git("tag", "--list").split())
    out = args.out or os.path.join(CHANGELOG_DIR, tag + ".md")
    if os.path.exists(out) and not args.force:
        sys.exit("changelog_draft: %s exists; read it, or pass --force to draft it again" % out)
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    print("%s: %d notes since %s; read and edit it, then commit it before starting the release"
          % (os.path.relpath(out, ROOT), text.count("\n- "), previous or "the start"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
