#include "audio.h"

#include <fstream>
#include <iostream>
#include <string>

#ifdef _WIN32

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mmsystem.h>

namespace
{
    const char* ALIAS = "deltabg";

    bool        g_open    = false;
    bool        g_muted   = false;
    int         g_volume  = 600;        // MCI volume range is 0..1000
    ULONGLONG   g_lastCheck = 0;

    bool fileExists(const std::string& path)
    {
        std::ifstream f(path, std::ios::binary);
        return f.good();
    }

    // Send one MCI command; prints the reason if it fails
    bool mci(const std::string& cmd, char* reply = nullptr, UINT replyLen = 0)
    {
        MCIERROR err = mciSendStringA(cmd.c_str(), reply, replyLen, nullptr);
        if (err != 0)
        {
            char msg[256] = {0};
            mciGetErrorStringA(err, msg, sizeof(msg));
            std::cerr << "[audio] '" << cmd << "' failed: " << msg << '\n';
            return false;
        }
        return true;
    }

    std::string exeFolder()
    {
        char buf[MAX_PATH] = {0};
        DWORD n = GetModuleFileNameA(nullptr, buf, MAX_PATH);
        std::string p(buf, n);
        size_t slash = p.find_last_of("\\/");
        return (slash == std::string::npos) ? std::string(".") : p.substr(0, slash);
    }

    std::string fullPath(const std::string& path)
    {
        char buf[MAX_PATH] = {0};
        DWORD n = GetFullPathNameA(path.c_str(), MAX_PATH, buf, nullptr);
        return (n == 0 || n >= MAX_PATH) ? path : std::string(buf, n);
    }

    void applyVolume(int v)
    {
        mci(std::string("setaudio ") + ALIAS + " volume to " + std::to_string(v));
    }
}

namespace audio
{
    bool start(const char* file, float volume)
    {
        if (g_open) return true;

        const std::string name = file;
        const std::string candidates[] = {
            name, "../" + name, "../../" + name, exeFolder() + "/" + name
        };

        std::string found;
        for (const std::string& c : candidates)
            if (fileExists(c)) { found = fullPath(c); break; }

        if (found.empty())
        {
            std::cerr << "[audio] sound file not found: " << name << '\n';
            return false;
        }

        if (!mci("open \"" + found + "\" type mpegvideo alias " + ALIAS))
            return false;

        g_open = true;
        g_volume = static_cast<int>(volume * 1000.0f);
        if (g_volume < 0) g_volume = 0;
        if (g_volume > 1000) g_volume = 1000;

        applyVolume(g_volume);
        return mci(std::string("play ") + ALIAS);
    }

    void update()
    {
        if (!g_open) return;

        // Check twice a second whether the track has ended, then loop it
        ULONGLONG now = GetTickCount64();
        if (now - g_lastCheck < 500) return;
        g_lastCheck = now;

        char mode[64] = {0};
        MCIERROR err = mciSendStringA((std::string("status ") + ALIAS + " mode").c_str(),
                                      mode, sizeof(mode), nullptr);
        if (err == 0 && std::string(mode) == "stopped")
            mci(std::string("play ") + ALIAS + " from 0");
    }

    bool toggleMute()
    {
        if (!g_open) return false;

        g_muted = !g_muted;
        applyVolume(g_muted ? 0 : g_volume);
        return g_muted;
    }

    void stop()
    {
        if (!g_open) return;

        mci(std::string("stop ") + ALIAS);
        mci(std::string("close ") + ALIAS);
        g_open = false;
    }
}

#else   // ------------------------------------------------------------ not Windows

namespace audio
{
    bool start(const char*, float)
    {
        std::cerr << "[audio] background sound is only implemented for Windows.\n";
        return false;
    }
    void update() {}
    bool toggleMute() { return false; }
    void stop() {}
}

#endif
