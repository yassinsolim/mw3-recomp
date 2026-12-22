"""Reading what a phone's screen says, for a script that must wait for a menu instead of for a time.

A title's menus open when they open: a Flip 2 at 60 Hz takes seconds longer than a Thor to load the multiplayer
lobby, and a script by the clock presses into the loading. The game's log says little of its menus, so the
screen is read: a picture of it (`adb screencap`) goes through Windows' own text recognition (`ocr.ps1`, built
into Windows 10 and 11, no package to install) and the words are matched loosely, as the recognition mistakes
letters ("Browse" comes back "Erowse") and a menu's highlighted entry cannot be told from the rest by it.
"""
import difflib
import os
import re
import subprocess
import tempfile
import time
from pathlib import Path

_SCRIPT = Path(__file__).resolve().parent / "ocr.ps1"
_TOKEN = re.compile(r"[a-z0-9]+")


def normalise(text):
    return " ".join(_TOKEN.findall(text.lower()))


def shows(text, phrase):
    """Whether the words of a screen show the phrase, to the letters the recognition gets wrong.

    A phrase that starts with `!` is shown when the screen does not show the rest of it. Several phrases
    separated by `|` are shown when any one is; separated by `&` (binding closer than `|`), when all are:
    `choose class|!choose team&!yes no` is a class menu, or a screen with neither the team menu nor a dialog."""
    if "|" in phrase:
        return any(shows(text, part) for part in phrase.split("|"))
    if "&" in phrase:
        return all(shows(text, part) for part in phrase.split("&"))
    if phrase.startswith("!"):
        return not shows(text, phrase[1:])
    words = normalise(text).split()
    wanted = normalise(phrase).split()
    if not wanted:
        return True
    # The recognition may join or split words: the letters alone, then the words one by one.
    if "".join(wanted) in "".join(words):
        return True
    for start in range(len(words) - len(wanted) + 1):
        if all(difflib.SequenceMatcher(None, words[start + at], word).ratio() >= 0.75 for at, word in enumerate(wanted)):
            return True
    return False


class Note(str):
    """What a device's list `reads` holds in place of a read's text for a line that is not a read: a read that
    failed and why, a press that was sent."""


def note(device, said):
    """Adds (the time, a Note) to the list `reads` of a device that has one."""
    kept = getattr(device, "reads", None)
    if kept is not None:
        kept.append((time.monotonic(), Note(said)))


def _masked(text, device=None):
    """A failed read's text without what names the user or the phone. Such a text is made to be quoted (the report,
    the `-- not read` line of `reads.txt`) and holds what adb, Python or PowerShell said: a file in the temp folder
    (the picture of the screen, adb's log) or under the user's folder (this script). The two folders are written
    `<temp>` and `<home>`, with either slash, single or doubled (an OSError says its file as Python writes a
    string), in any case of the letters on Windows; a device's serial (a phone on Wi-Fi: its address) is written
    `<serial>`. A path that a cut or a line break of the text divides is not found. A text that was masked before
    comes back as it is (a failed screenshot's is masked where it is made, and again with any other error's in
    `read`)."""
    for folder, stand_in in ((tempfile.gettempdir(), "<temp>"), (os.path.expanduser("~"), "<home>")):
        parts = [re.escape(part) for part in re.split(r"[\\/]+", folder) if part]
        if not parts or not Path(folder).is_absolute() or Path(folder).parent == Path(folder):
            continue
        begins = r"[\\/]+" if folder[0] in "\\/" else ""
        text = re.sub(begins + r"[\\/]+".join(parts) + r"(?![\w~-])", lambda found: stand_in, text,
                      flags=re.IGNORECASE if os.name == "nt" else 0)
    if device is not None:
        text = "<serial>".join(part.replace(device.serial, "<serial>") for part in text.split("<serial>"))
    return text


def read(device, folder=None):
    """The text on the phone's screen now. A device that has a list `reads` gets (the time, the text) of each read
    added to it: a run keeps what the recognition said (m3o5's reads that lost CHOOSE TEAM were not kept, so what
    they said instead could not be looked at). A read that fails is raised as before and leaves a Note with its
    time and the reason there (m3r3's reads end at 42.6 s with nothing after them: the read that failed and
    stopped its menu script left no line)."""
    try:
        text = recognise(device, folder)
    except (RuntimeError, OSError, subprocess.SubprocessError) as error:
        note(device, f"not read: {_masked(str(error), device)}")
        raise
    kept = getattr(device, "reads", None)
    if kept is not None:
        kept.append((time.monotonic(), text))
    return text


def _said(device, raw):
    """The first part of what a call wrote, on one line, masked before it is cut."""
    if isinstance(raw, bytes):
        raw = raw.decode(errors="replace")
    return _masked(" ".join((raw or "").split()), device)[:200]


def _no_screenshot(device, gave):
    """The error of a screenshot call that gave no picture."""
    return RuntimeError(_masked(f"the phone gave no screenshot: {gave}", device))


def recognise(device, folder=None):
    """A picture of the phone's screen, read by Windows' text recognition.

    A call that gives no picture is a RuntimeError that says what it gave instead: the return code, how many bytes
    of output (and how they begin: output that is not a picture may be a message), and the first part of its error
    text; a call that does not end in its time is one too, and says that."""
    folder = folder or tempfile.gettempdir()
    picture = Path(folder) / f"vq_screen_{os.getpid()}.png"
    try:
        shot = subprocess.run([device.adb_path, "-s", device.serial, "exec-out", "screencap", "-p"],
                              capture_output=True, timeout=60, stdin=subprocess.DEVNULL)
    except subprocess.TimeoutExpired as error:
        raise _no_screenshot(device, f"screencap did not end in {error.timeout:g} s, "
                                     f"{len(error.stdout or b'')} bytes of output by then, "
                                     f"error text: {_said(device, error.stderr) or 'none'}") from error
    if not shot.stdout.startswith(b"\x89PNG"):
        begins = f" beginning {shot.stdout[:40]!r}" if shot.stdout else ""
        raise _no_screenshot(device, f"screencap returned {shot.returncode}, {len(shot.stdout)} bytes of output"
                                     f"{begins}, error text: {_said(device, shot.stderr) or 'none'}")
    picture.write_bytes(shot.stdout)
    try:
        return words_of(picture)
    finally:
        picture.unlink(missing_ok=True)


def words_of(picture):
    """The text of a picture (a file), by Windows' text recognition: a screenshot, or a frame of a recording."""
    try:
        done = subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", str(_SCRIPT), str(picture)],
                              capture_output=True, text=True, errors="replace", timeout=60, stdin=subprocess.DEVNULL)
    except subprocess.TimeoutExpired as error:
        raise RuntimeError(f"Windows' text recognition (ocr.ps1) did not end in {error.timeout:g} s") from error
    if done.returncode:
        raise RuntimeError("reading the screen needs Windows' text recognition (ocr.ps1): "
                           f"{_masked(done.stderr.strip())[:300]}")
    return done.stdout.strip()


def wait_for(device, phrase, timeout, every=1.0):
    """(whether the screen showed the phrase before `timeout` seconds, the last text read)."""
    deadline = time.monotonic() + timeout
    text = ""
    while True:
        text = read(device)
        if shows(text, phrase):
            return True, text
        if time.monotonic() >= deadline:
            return False, text
        time.sleep(every)
