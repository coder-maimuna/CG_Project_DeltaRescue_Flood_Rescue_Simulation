// Background sound for DeltaRescue.
//
// Windows: uses the built-in MCI player (winmm), so there is no extra library
// to download and mp3 files play directly.
// Other systems: the calls below do nothing (the simulation still runs).
#pragma once

namespace audio
{
    // Start looping `file` (e.g. "assets/village_ambience.mp3"). volume is 0..1.
    // The file is searched relative to the working directory, one folder up,
    // and next to the .exe. Returns false if it could not be played.
    bool start(const char* file, float volume = 0.6f);

    // Call once per frame: restarts the track when it reaches the end.
    void update();

    // Mute / unmute. Returns true if the sound is muted afterwards.
    bool toggleMute();

    // Stop and release the audio device.
    void stop();
}
