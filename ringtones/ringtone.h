// 🎵 Parse a ringtone .json into playable notes, on the board.
//
// The .json files next to this header are the single source of truth — the
// same files MicroPython reads via __init__.py. Nothing is generated: the
// sketch embeds the JSON bytes verbatim at compile time and parses them at
// boot, so editing the .json is all it takes to change the tune.
//
// Usage — the #embed block must live in the sketch, because #embed is a
// preprocessor directive and cannot be hidden inside a macro:
//
//     #include "ringtones/ringtone.h"
//
//     static const char MARIO_JSON[] = {
//     #embed "ringtones/mario_bros.json"
//       , '\0'
//     };
//
//     Ringtone mario;
//
//     void setup() {
//       if (!mario.begin(MARIO_JSON)) { /* mario.error() says why */ }
//     }
//
// ⚠️ #embed resolves relative to the sketch folder, and a sketch can only
//    reach its own folder and subfolders — "../ringtones/..." does NOT work
//    under arduino-cli, which compiles from a copied build directory.

#ifndef RINGTONE_H
#define RINGTONE_H

#include <stdint.h>
#include <string.h>
#include <ArduinoJson.h>

#ifndef RINGTONE_MAX_NOTES
#define RINGTONE_MAX_NOTES 64  // 🔢 Mario is 38; raise this for a longer tune
#endif

// 🩹 Step over any leading `#line` directives in embedded text.
//
//    arduino-cli stages every file in the sketch tree with a `#line` directive
//    prepended — it does that so compiler errors point back at the original
//    path, and it does it to NON-SOURCE files too. #embed then faithfully
//    embeds those bytes, so what reaches the parser starts with
//
//        #line 1 "/home/arepa/PicoBricks/timer_steps.json"
//        {"title": ...
//
//    which is not JSON, and every parse fails with a useless error.
//
// ⚠️ Verified 2026-09-27 by finding that exact string in the compiled .o. A
//    host g++ build does NOT reproduce it, because g++ reads the pristine file
//    — which is precisely why this slipped past host-only testing. Any future
//    check of embedded data must run on the board, not just on a PC.
inline const char* skipEmbedDirectives(const char* text) {
  if (!text) return text;
  while (*text == '#') {
    while (*text && *text != '\n') text++;
    if (*text == '\n') text++;
  }
  return text;
}

struct RingtoneNote {
  // 🔠 Padded to 3 chars, so a short name fully overwrites the previous one
  //    on the OLED — no leftover pixels, no clearing needed.
  char name[4];
  int freq;         // 📢 Hz. 0 means a rest: stay silent, LED off.
  uint8_t r, g, b;  // 🌈 Colour for this pitch.
  int ms;           // ⏱️ Duration at 1x speed.
};

class Ringtone {
 public:
  // 📂 Parse embedded JSON text. Returns false and sets error() on failure.
  bool begin(const char* json) {
    _count = 0;
    _error = nullptr;

    // 🧹 Scoped so the parse document's heap is handed back before playback —
    //    only the flat _notes array outlives this function.
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, skipEmbedDirectives(json));
    if (err) {
      _error = err.c_str();
      return false;
    }

    JsonObjectConst palette = doc["palette"];
    JsonObjectConst pitches = doc["pitches"];
    JsonArrayConst notes = doc["notes"];
    if (palette.isNull() || pitches.isNull() || notes.isNull()) {
      _error = "json missing palette, pitches or notes";
      return false;
    }

    strlcpy(_title, doc["title"] | "untitled", sizeof(_title));

    for (JsonArrayConst entry : notes) {
      if (_count >= RINGTONE_MAX_NOTES) {
        _error = "too many notes; raise RINGTONE_MAX_NOTES";
        return false;
      }

      const char* pitch = entry[0];
      if (pitch == nullptr) {
        _error = "note is not a [pitch, ms] pair";
        return false;
      }

      // 🛡️ Fail here, naming nothing but failing loudly, rather than playing
      //    a silent wrong note and leaving you guessing at 2 a.m.
      JsonVariantConst freq = pitches[pitch];
      if (freq.isNull()) {
        _error = "unknown pitch in notes";
        return false;
      }

      RingtoneNote& out = _notes[_count];
      out.freq = freq.as<int>();
      out.ms = entry[1] | 0;

      if (out.freq == 0) {  // 🤫 A rest: silent, LED off
        strcpy(out.name, "-- ");
        out.r = out.g = out.b = 0;
      } else {
        pad3(out.name, pitch);

        // 🌈 Colour is keyed by pitch class — the octave digits come off, so
        //    the same note is always the same colour. Sharps are their own
        //    class: A#4 is magenta while A4 is blue.
        char cls[8];
        pitchClass(cls, sizeof(cls), pitch);
        JsonArrayConst rgb = palette[cls];
        if (rgb.isNull()) {
          _error = "pitch has no palette entry";
          return false;
        }
        out.r = rgb[0] | 0;
        out.g = rgb[1] | 0;
        out.b = rgb[2] | 0;
      }

      _count++;
    }

    return true;
  }

  const char* title() const { return _title; }
  int count() const { return _count; }
  const char* error() const { return _error ? _error : "ok"; }
  const RingtoneNote& operator[](int i) const { return _notes[i]; }

 private:
  // 🔠 Copy `src` into a fixed 3-char field, space-padded, always NUL ended.
  static void pad3(char* dst, const char* src) {
    int i = 0;
    for (; i < 3 && src[i]; i++) dst[i] = src[i];
    for (; i < 3; i++) dst[i] = ' ';
    dst[3] = '\0';
  }

  // 🌈 "A#4" -> "A#", "E5" -> "E": strip the trailing octave digits.
  static void pitchClass(char* dst, size_t cap, const char* src) {
    size_t len = strlen(src);
    while (len > 0 && src[len - 1] >= '0' && src[len - 1] <= '9') len--;
    if (len > cap - 1) len = cap - 1;
    memcpy(dst, src, len);
    dst[len] = '\0';
  }

  char _title[24] = "untitled";
  RingtoneNote _notes[RINGTONE_MAX_NOTES];
  int _count = 0;
  const char* _error = nullptr;
};

#endif  // RINGTONE_H
