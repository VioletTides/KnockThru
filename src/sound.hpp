#pragma once

namespace knockthru {

// The click that SteamVR's dashboard plays for every button and switch, and a
// few more Steam UI sounds. They play from the SteamVR or Steam install through
// PulseAudio (PipeWire on the Frame). If a file or libpulse-simple is missing,
// that sound stays silent.
//
// Opening an audio stream takes about 250 ms on the Frame, and an open stream
// costs PipeWire about 2% of a core. Like Steam's own UI, a background thread
// opens the stream when needed and closes it after 10 s without a click.

// Steam UI sounds KnockThru plays, from the same folder as the click.
enum class Sound { Click, Positive, Negative, Achievement };

// Opens the stream ahead of a click, for example when the panel appears.
void prepare_click();
// Plays the click without waiting for it.
void play_click();
// Whether `sound` can play: its file is 16-bit PCM and the sound server worked last time. The first call
// per sound reads the file, so call it ahead, for example when a calibration starts.
bool sound_available(Sound sound);
// Plays `sound` without waiting for it. False if it can't play, so the caller can give other feedback.
bool play_sound(Sound sound);

} // namespace knockthru
