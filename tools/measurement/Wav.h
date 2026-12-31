// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

// Mono WAV files for the tools: reads 16 and 24 bit PCM and 32 bit float (the first channel), writes
// 32 bit float. Sizes in the file are checked against the file's real length.

#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

struct Wav
{
    double sampleRate = 48000.0;
    std::vector<float> samples;

    static Wav read(const std::string& path)
    {
        std::ifstream file(path, std::ios::binary);

        if (!file)
            throw std::runtime_error("cannot open " + path);

        const std::vector<char> d((std::istreambuf_iterator<char>(file)), {});
        const auto u16 = [&](std::size_t i) { std::uint16_t v; std::memcpy(&v, &d[i], 2); return v; };
        const auto u32 = [&](std::size_t i) { std::uint32_t v; std::memcpy(&v, &d[i], 4); return v; };

        if (d.size() < 12 || std::memcmp(d.data(), "RIFF", 4) != 0 || std::memcmp(&d[8], "WAVE", 4) != 0)
            throw std::runtime_error(path + ": not a WAV file");

        Wav w;
        int format = 0, channels = 0, bits = 0;

        for (std::size_t at = 12; at + 8 <= d.size();)
        {
            const std::size_t size = u32(at + 4), body = at + 8, left = d.size() - body;

            if (std::memcmp(&d[at], "fmt ", 4) == 0 && size >= 16 && size <= left)
            {
                format = u16(body);
                channels = u16(body + 2);
                w.sampleRate = u32(body + 4);
                bits = u16(body + 14);

                if (format == 0xfffe && size >= 26)
                    format = u16(body + 24);
            }
            else if (std::memcmp(&d[at], "data", 4) == 0)
            {
                const bool known = (format == 1 && (bits == 16 || bits == 24)) || (format == 3 && bits == 32);

                if (!known || channels < 1)
                    throw std::runtime_error(path + ": only 16/24 bit PCM and 32 bit float are read");

                const auto width = static_cast<std::size_t>(bits / 8);
                const auto step = width * static_cast<std::size_t>(channels);
                const auto frames = std::min(size, left) / step;
                w.samples.resize(frames);

                for (std::size_t i = 0; i < frames; ++i)
                {
                    const char* p = &d[body + i * step];

                    if (format == 3)
                        std::memcpy(&w.samples[i], p, 4);
                    else
                    {
                        std::int32_t v = 0;
                        std::memcpy(reinterpret_cast<char*>(&v) + (4 - width), p, width);
                        w.samples[i] = static_cast<float>(v / 2147483648.0);
                    }
                }

                return w;
            }

            if (size > left)
                break;

            at = body + size + (size & 1);
        }

        throw std::runtime_error(path + ": no audio found");
    }

    void write(const std::string& path) const
    {
        std::ofstream file(path, std::ios::binary);
        const auto put = [&](auto v) { file.write(reinterpret_cast<const char*>(&v), sizeof v); };
        const auto bytes = static_cast<std::uint32_t>(samples.size() * 4);
        const auto rate = static_cast<std::uint32_t>(sampleRate);
        file.write("RIFF", 4), put(36u + bytes), file.write("WAVEfmt ", 8), put(16u);
        put(std::uint16_t{3}), put(std::uint16_t{1}), put(rate), put(rate * 4), put(std::uint16_t{4});
        put(std::uint16_t{32}), file.write("data", 4), put(bytes);
        file.write(reinterpret_cast<const char*>(samples.data()), bytes);

        if (!file)
            throw std::runtime_error("cannot write " + path);
    }
};
