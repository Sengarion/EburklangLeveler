// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

// leveler-render: runs the reference model on a WAV file, or on every row of the recordings.
//
//   leveler-render in.wav out.wav [--peak-reduction 0..10] [--mode compress|limit] [--gain-db G]
//                  [--oversampling 1|2|4|8] [--linear-amplifier] [--full-scale-dbu D] [--gr gr.wav]
//   leveler-render --rows data/converted/train out.npy [--oversampling N] [--rate 48000] [--dial-scale 1]
//                  [--from S] [--seconds S] [--amplifier]
//
// The first form shifts the output back by the model's latency. The second one leaves the amplifier
// linear (unless told otherwise) and applies the recordings' gain, so the result compares with y.npy directly.
// The dial number in z.npy times --dial-scale is the model's 0 to 10.

#include "../fit/Npy.h"
#include "Wav.h"
#include "dsp/ReferenceLeveler.h"

#include <atomic>
#include <cstdio>
#include <iostream>
#include <thread>

using namespace eburklangleveler::dsp;

namespace
{
std::vector<float> render(const float* x, std::size_t n, double rate, const ReferenceSettings& s,
                          std::vector<float>* reduction = nullptr)
{
    ReferenceLeveler model(s, rate);
    const auto late = static_cast<std::size_t>(model.latency());
    std::vector<float> y(n);

    if (reduction != nullptr)
        reduction->assign(n, 0.0f);

    for (std::size_t i = 0; i < n + late; ++i)
    {
        const double v = model.process(i < n ? static_cast<double>(x[i]) : 0.0);

        if (i >= late)
            y[i - late] = static_cast<float>(v);

        if (reduction != nullptr && i < n)
            (*reduction)[i] = static_cast<float>(model.getGainReductionDb());
    }

    return y;
}

} // namespace

int main(int argc, char** argv)
try
{
    ReferenceSettings s;
    std::string in, out, reductionPath;
    bool rows = false, rowAmplifier = false;
    double rate = 48000.0, dialScale = 1.0, from = 0.0, seconds = 0.0;

    for (int i = 1; i < argc; ++i)
    {
        const std::string a = argv[i];
        const auto next = [&]() -> std::string
        {
            if (++i >= argc)
                throw std::runtime_error(a + " needs a value");

            return argv[i];
        };

        if (a == "--rows") rows = true;
        else if (a == "--amplifier") rowAmplifier = true;
        else if (a == "--rate") rate = std::stod(next());
        else if (a == "--dial-scale") dialScale = std::stod(next());
        else if (a == "--from") from = std::stod(next());
        else if (a == "--seconds") seconds = std::stod(next());
        else if (a == "--peak-reduction") s.peakReduction = std::stod(next());
        else if (a == "--mode") s.mode = next() == "limit" ? Mode::Limit : Mode::Compress;
        else if (a == "--gain-db") s.gainDb = std::stod(next());
        else if (a == "--oversampling") s.oversampling = std::stoi(next());
        else if (a == "--linear-amplifier") s.amplifier = false;
        else if (a == "--full-scale-dbu") s.fullScaleDbu = std::stod(next());
        else if (a == "--gr") reductionPath = next();
        else if (a.rfind("--", 0) == 0) throw std::runtime_error("unknown option " + a);
        else (in.empty() ? in : out) = a;
    }

    if (in.empty() || out.empty())
        throw std::runtime_error("usage: leveler-render in.wav out.wav [options]; see the source for them");

    if (!rows)
    {
        auto w = Wav::read(in);
        Wav reduction{w.sampleRate, {}};
        w.samples = render(w.samples.data(), w.samples.size(), w.sampleRate, s,
                           reductionPath.empty() ? nullptr : &reduction.samples);
        w.write(out);

        if (!reductionPath.empty())
            reduction.write(reductionPath);

        return 0;
    }

    const Npy x(in + "/x.npy"), z(in + "/z.npy");
    const auto first = std::min(static_cast<std::size_t>(from * rate), x.columns);
    const auto count = seconds > 0.0 ? std::min(static_cast<std::size_t>(seconds * rate), x.columns - first) : x.columns - first;
    std::vector<std::vector<float>> y(x.rows);
    std::atomic<std::size_t> next{0};
    std::vector<std::thread> pool;

    for (unsigned t = 0; t < std::max(2u, std::thread::hardware_concurrency() - 4); ++t)
        pool.emplace_back(
            [&]
            {
                for (std::size_t r; (r = next++) < x.rows;)
                {
                    ReferenceSettings row = s;
                    row.peakReduction = z.row(r)[0] * dialScale;
                    row.mode = z.row(r)[1] > 0.5f ? Mode::Limit : Mode::Compress;
                    row.gainDb = 20.0 * std::log10(row.mode == Mode::Limit ? 0.6711 : 0.6766);
                    row.amplifier = rowAmplifier;
                    y[r] = render(x.row(r) + first, count, rate, row);
                }
            });

    for (auto& t : pool)
        t.join();

    writeNpy(out, y);
}
catch (const std::exception& e)
{
    std::cerr << "error: " << e.what() << '\n';
    return 1;
}
