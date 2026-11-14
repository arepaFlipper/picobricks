"""🎵 Ringtones, loaded from JSON at runtime.

Each ringtone is one `<name>.json` file in this folder — that file is the single
source of truth, and nothing is generated from it. MicroPython reads it directly
(here); a sketch embeds the same bytes at compile time with `#embed` and parses
them at boot via `ringtone.h`. Editing the .json is all it takes to change the
tune on either side.

    from ringtones import load
    tune = load("mario_bros")
    for name, freq, colour, ms in tune.notes:
        ...

Available: mario_bros, mario_lose_a_life, one_up, correct, wrong.
"""

import json

# 📁 Where to look for <name>.json.
#
#    MicroPython does not reliably define __file__ (it is absent in frozen
#    builds), so the package cannot ask where it lives. Instead try the places
#    it can actually be, in order:
#      "ringtones/"  — running from the repo root, or from the board root where
#                      the package was copied to /ringtones
#      "/ringtones/" — absolute, for when the cwd is a chapter subfolder
#      ""            — the JSON sitting loose next to the script
_SEARCH_PATHS = ("ringtones/", "/ringtones/", "")


def _rest_or_pad(pitch):
    """🔠 Display name: exactly 3 characters, so it overwrites cleanly."""
    return "-- " if pitch == "REST" else (pitch + "   ")[:3]


def _pitch_class(pitch):
    """🌈 Strip the octave digits: "A#4" -> "A#", "E5" -> "E".

    Colour is keyed by pitch class, so the same note is always the same colour.
    Sharps are their own class — A#4 is magenta while A4 is blue.
    """
    i = len(pitch)
    while i > 0 and pitch[i - 1].isdigit():
        i -= 1
    return pitch[:i]


class Ringtone:
    """One loaded tune: a title and a flat list of notes."""

    def __init__(self, title, notes):
        self.title = title
        # 🛡️ Each note carries its own duration, so there are no parallel
        #    arrays left to fall out of sync with each other.
        self.notes = notes  # [(name, freq, (r, g, b), ms), ...]

    def __len__(self):
        return len(self.notes)


def _open_json(name):
    # ⚠️ No `raise ... from err` here: MicroPython has no exception chaining and
    #    rejects the syntax at *parse* time, so a single `from` would stop this
    #    whole module from importing on the board while working fine on a PC.
    for prefix in _SEARCH_PATHS:
        try:
            return open(prefix + name + ".json")
        except OSError:  # 📁 Not here — try the next candidate
            pass
    raise OSError(
        "ringtone %r not found; looked in %s"
        % (name, ", ".join([repr(p) for p in _SEARCH_PATHS]))
    )


def load(name):
    """📂 Read `<name>.json` and resolve it into playable notes."""
    handle = _open_json(name)
    try:
        data = json.load(handle)
    finally:
        handle.close()

    palette = data["palette"]
    pitches = data["pitches"]

    notes = []
    for index, entry in enumerate(data["notes"]):
        pitch, ms = entry[0], entry[1]

        # 🛡️ Fail here, naming the bad note, rather than raising a bare KeyError
        #    deep inside the playback loop with the buzzer still sounding.
        if pitch not in pitches:
            raise ValueError("note %d: unknown pitch %r" % (index, pitch))

        freq = pitches[pitch]
        if freq == 0:
            colour = (0, 0, 0)  # 🤫 A rest: silent, LED off
        else:
            cls = _pitch_class(pitch)
            if cls not in palette:
                raise ValueError("note %d: pitch %r has no palette entry %r" % (index, pitch, cls))
            colour = tuple(palette[cls])

        notes.append((_rest_or_pad(pitch), freq, colour, ms))

    return Ringtone(data["title"], notes)
