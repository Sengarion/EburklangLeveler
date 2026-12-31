// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

// leveler-fit: fits the gain-reduction loop to recorded input/output pairs and scores it.
//
// It runs the plugin's own dsp::ControlPath on the recorded input, predicts the output as
// reference gain * x * gain, and compares 10 ms frame energies with the recorded output. A frame's
// error is 10 log10(predicted / recorded) in dB. Not scored: frames whose input is below -50 dBFS, the
// first second, and the frames make_mask.py found faulty in the recordings without compression. This is an error in the output's level envelope, so in the gain reduction;
// the photocell itself was never measured.
//
// Fitting is Levenberg-Marquardt on those errors, with Huber weights so a few odd frames can't
// steer it. Parameters are fitted as logarithms, which keeps them positive.
//
// Usage: leveler-fit <data/converted> <model a|b|c|d|e> <fit|eval> [options]
//   --split train|test      [train]
//   --from S --seconds S    part of each row to run          [0, all]
//   --rows all|compress|limit, --hold-out K[,K...]  leave these Peak Reduction indices out of the fit
//   --only-held-out         score only the held-out positions
//   --set name=value, --freeze name[,name...], --free name[,name...], --params FILE, --save FILE
//   --iterations N [25], --threads N [14], --limit-value V: the z value that means Limit [1]
//   --trace DIR             write each row's frames as CSV
//   --render FILE           write the model's output as .npy, all rows of the split in their order
//   --rate HZ               sample rate of the recordings, a multiple of 100 [48000]
//   --mask NAME             mask file in the split's folder, one row or one per recording [mask.npy]
//   --harmonics WEIGHT      fit the harmonics of harmonics.py too; --second WEIGHT adds the second one
//   --above HZ              compare levels above this frequency only [0 = everything]. The recorded units
//                           add a slow wobble below 10 Hz under heavy reduction (docs/MEASUREMENTS.md)
//   --from-start            score the first second too: the photocell comes out of long darkness there
//   --fine                  run the light loop at twice the sample rate, as good as the finished model in
//                           the treble too; takes twice as long
//   --recorded FILE         as --gains, for the recording
//   --gains FILE            write the model's gain per 10 ms frame in dB as .npy, rows as run
//   --also ROOT,SPLIT,HZ,MASK,FROM,SECONDS   add recordings of a second unit to the fit; may be given
//                           again for another passage of the same recordings (same ROOT and SPLIT).
//                           Its dial gains and reference levels are parameters of their own, "u2.".
//   --also-hold-out K[,K...]  leave these Peak Reduction indices of the second unit out
//   --own name[,name...]    the second unit gets its own value of these shared constants, "u2.name";
//                           a parameter file that has such values does the same
//   --unit 2                the main recordings are the second unit's: use the "u2." parameters
//   --interpolate-knobs     give the held-out positions the gain their neighbours suggest
//
// Eight parameter sets run side by side (dsp::Lanes), so a Jacobian costs about an eighth.

#include "Npy.h"
#include "dsp/ControlPath.h"
#include "dsp/OutputResponse.h"
#include "dsp/Oversampler.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstdio>
#include <fstream>
#include <functional>
#include <iostream>
#include <memory>
#include <set>
#include <sstream>
#include <thread>
#include <vector>

namespace dsp = eburklangleveler::dsp;

namespace
{
constexpr double huberDb = 2.0;

struct Parameter
{
    std::string name;
    double value;
    double low, high;
    bool frozen = false;
    int knob = -1; ///< Peak Reduction index this value belongs to; -1 = every row
    int unit = 0;  ///< the recorded unit this value belongs to; 0 = every unit
};

using Parameters = std::vector<Parameter>;

double get(const Parameters& ps, const std::string& name)
{
    for (const auto& p : ps)
        if (p.name == name)
            return p.value;

    throw std::runtime_error("no parameter " + name);
}

std::string prefix(int unit)
{
    return unit == 2 ? "u2." : "";
}

/** knobs[u]: how many dial positions unit u + 1 has; 0 = that unit isn't there. */
Parameters makeParameters(char model, const std::array<int, 2>& knobs)
{
    // The light law's steepness is a unit, not a parameter: scaling the drive (every knob gain and
    // the driver limit) by k is the same as dividing it by sqrt(k). It stays at 8.
    Parameters ps{{"limitohms", 2700.0, 10.0, 50000.0, true}, // R7; --free limitohms fits it
                  {"compressohms", 1.0e-6, 1.0e-6, 50000.0, true}, // left at R7's place in Compress: a switch that leaks
                  {"scale", 100.0, 0.5, 1.0e8},
                  {"driver", 1000.0, 0.01, 1.0e6},
                  {"knee", 4.0, 1.0, 12.0, true},
                  {"asymmetry", 1.0, 0.05, 20.0, true},
                  {"nonohmic", 1.0e-6, 1.0e-6, 100.0, true},
                  // The output's own response, measured without gain reduction: never fitted here.
                  {"coupling", 1.0e-4, 1.0e-4, 100.0, true},
                  {"rise10", 1.0e-9, 1.0e-9, 10.0, true},
                  {"rise20", 1.0e-9, 1.0e-9, 10.0, true},
                  {"highpass", 10.0, 0.01, 1000.0},
                  {"shelfhz", 1000.0, 50.0, 20000.0},
                  {"shelfgain", 0.8, 0.02, 20.0},
                  {"lowpass", 15000.0, 500.0, 200000.0},
                  {"cathodelift", 1.0, 0.1, 20.0, true},
                  {"panelhz", 50.0, 0.001, 5000.0}};

    if (model == 'a')
        ps.insert(ps.end(), {{"attack", 0.010, 1e-5, 1.0}, {"release", 0.100, 1e-3, 10.0}});
    else if (model == 'b')
        ps.insert(ps.end(), {{"attack", 0.010, 1e-5, 1.0},
                             {"halfrelease", 0.060, 1e-3, 5.0},
                             {"share", 0.35, 0.01, 0.99},
                             {"charge", 1.0, 0.01, 60.0},
                             {"relmin", 0.5, 0.01, 60.0},
                             {"relmax", 3.0, 0.01, 100.0},
                             {"exposurecharge", 5.0, 0.05, 100.0},
                             {"exposuredecay", 10.0, 0.05, 200.0}});
    else
        ps.insert(ps.end(), {{"decay", 0.2, 1e-3, 20.0},
                             {"density", 1.0, 1e-3, 1e3},
                             {"order", 1.0, 0.01, 12.0},
                             {"attackratio", 3.0, 0.05, 100.0},
                             {"share1", 0.1, 1e-4, 5.0},
                             {"fill1", 0.3, 1e-3, 60.0},
                             {"empty1", 1.0, 1e-2, 100.0},
                             {"share2", 0.03, 1e-4, 5.0},
                             {"fill2", 5.0, 1e-2, 200.0},
                             {"empty2", 8.0, 1e-1, 400.0}});

    if (model == 'e') // the ladder takes from the free carriers and gives back
        ps = [&]
        {
            auto e = ps;
            e.erase(e.end() - 11, e.end()); // model C's cell, and "panelhz"
            e.insert(e.end(), {{"chargerate", 1.6e6, 1.0, 1.0e12},
                               {"decay", 0.02, 1e-4, 20.0},
                               {"sensitisation", 0.4, 1e-6, 10.0},
                               {"sensitisationseconds", 0.8, 1e-3, 60.0},
                               {"ladder", 3.0, 1e-5, 1000.0},
                               {"ladderslope", 1.0, 0.01, 10.0},
                               {"ladderseconds", 0.025, 1e-3, 5.0},
                               {"capture", 8.0, 1e-3, 1e5},
                               {"middledensity", 1e-9, 1e-9, 1e3, true},
                               {"middlecapture", 3.6, 1e-2, 1e6, true},
                               {"middleseconds", 0.04, 1e-3, 10.0, true},
                               {"deepdensity", 1e-9, 1e-9, 1e5, true},
                               {"deepcapture", 0.03, 1e-6, 1e3, true},
                               {"deepseconds", 1e4, 1.0, 1e5, true},
                               {"bound", 1e-9, 1e-9, 1e3, true},
                               {"boundhalf", 0.3, 1e-4, 1e3, true},
                               {"quick", 1e-9, 1e-9, 10.0, true},
                               {"quickseconds", 2e-4, 1e-5, 0.01, true}});
            return e;
        }();

    if (model == 'd') // C with the slow second trap replaced by the ladder of saturating traps
    {
        std::erase_if(ps, [](const Parameter& p)
                      { return p.name == "share2" || p.name == "fill2" || p.name == "empty2"; });
        ps.insert(ps.end(), {{"ladder", 0.05, 1e-5, 10.0},
                             {"ladderslope", 0.7, 0.01, 10.0},
                             {"ladderseconds", 0.1, 0.005, 5.0},
                             {"capture", 5.0, 1e-3, 1e5}});
    }

    for (int unit = 1; unit <= 2; ++unit)
    {
        const int count = knobs[static_cast<std::size_t>(unit - 1)];

        if (count == 0)
            continue;

        // Output / input without gain reduction
        ps.push_back({prefix(unit) + "reference", 0.6766, 0.05, 20.0, true, -1, unit});
        ps.push_back({prefix(unit) + "referencelimit", 0.6711, 0.05, 20.0, true, -1, unit});

        for (int k = 0; k < count; ++k)
            ps.push_back({prefix(unit) + "knob" + std::to_string(k),
                          k < 2 ? 0.01 : 0.9 * std::pow(10.0, 0.35 * k), 1e-3, 1e7, false, k, unit});
    }

    return ps;
}

struct Row
{
    std::size_t index;
    int knob;
    dsp::Mode mode;
    const float* x;
    const float* y;
    const float* mask = nullptr; ///< 1 = scored, per 10 ms frame from the start of the recording
    double rate = 48000.0;
    std::size_t first = 0, count = 0; ///< samples to run
    int unit = 1;

    // Harmonics of the sweeps (tools/dataset/harmonics.py): eight numbers per window
    const float* phase = nullptr;
    const float* windows = nullptr;
    std::size_t windowCount = 0;

    std::size_t lastWindowEnd() const
    {
        const float* w = windows + 8 * (windowCount - 1);
        return static_cast<std::size_t>(w[0] + w[2]);
    }

    std::size_t frameSamples() const { return static_cast<std::size_t>(rate / 100.0); }

    /** Does this parameter play a part in this row? */
    bool uses(const Parameter& p) const
    {
        return (p.unit == 0 || p.unit == unit) && (p.knob < 0 || p.knob == knob);
    }
};

struct Frames
{
    std::vector<double> error;     ///< predicted minus recorded, dB
    std::vector<double> harmonics; ///< difference relative to the recorded harmonic, times 8.7: near dB
    std::vector<double> inputDb, recordedDb, modelDb;
    std::vector<float> audio;
};

struct Options
{
    bool render = false;
};

double harmonicWeight = 0.0; ///< of the mean squared harmonic error, against the levels' mean square
double secondHarmonic = 0.0; ///< weight of the second harmonic's error against the third's

using Lanes = dsp::Lanes;
constexpr std::size_t lanes = dsp::laneCount;
using FittedCell = dsp::TrappingCell<Lanes, true>;

/** Eight parameter sets as one: value(name)[k] is set k's. Missing sets repeat the last one. */
struct Bundle
{
    const Parameters* sets;
    std::size_t count;
    int unit = 1;

    /** The unit's own value if it has one, or else the shared one. */
    Lanes operator()(const std::string& name) const
    {
        const auto own = prefix(unit) + name;
        const auto& all = sets[0];
        const bool has = std::any_of(all.begin(), all.end(),
                                     [&](const Parameter& p) { return p.name == own; });
        Lanes v{};

        for (std::size_t k = 0; k < lanes; ++k)
            v[k] = get(sets[std::min(k, count - 1)], has ? own : name);

        return v;
    }
};

double db(double power)
{
    return 10.0 * std::log10(std::max(power, 1.0e-20));
}

bool fromStart = false; ///< score the first second too
bool fineLoop = false; ///< run the light loop at twice the recordings' rate

double scoredAboveHz = 0.0; ///< levels are compared above this frequency; 0 = everything

/** Fourth-order Butterworth high-pass, for the recording and the model alike. */
template <typename T>
class ScoringHighpass
{
public:
    ScoringHighpass(double hz, double rate)
    {
        const double k = std::tan(std::numbers::pi * hz / rate);

        for (int i = 0; i < 2; ++i)
        {
            const double damping = 2.0 * std::cos(std::numbers::pi * (2 * i + 1) / 8.0), a0 = 1.0 + damping * k + k * k;
            b[i] = 1.0 / a0;
            a1[i] = 2.0 * (k * k - 1.0) / a0;
            a2[i] = (1.0 - damping * k + k * k) / a0;
        }
    }

    T operator()(T x)
    {
        for (int i = 0; i < 2; ++i)
        {
            const T y = b[i] * x + s1[i];
            s1[i] = -2.0 * b[i] * x - a1[i] * y + s2[i];
            s2[i] = b[i] * x - a2[i] * y;
            x = y;
        }

        return x;
    }

private:
    double b[2]{}, a1[2]{}, a2[2]{};
    T s1[2]{}, s2[2]{};
};

/** Runs up to eight parameter sets over one row. */
template <typename Cell>
std::vector<Frames> runCell(const Row& row, const Bundle& p, const typename Cell::Params& cell,
                            const Options& o, bool keep)
{
    dsp::SidechainParams<Lanes> s;
    s.scale = p("scale");
    s.driverLimit = p("driver");
    s.driverKnee = p("knee");
    s.asymmetry = p("asymmetry");
    s.nonOhmic = p("nonohmic");
    s.asInModelsAToD = !std::is_same_v<Cell, FittedCell>;
    s.highpassHz = p("highpass");
    s.shelfHz = p("shelfhz");
    s.shelfGain = p("shelfgain");
    s.lowpassHz = p("lowpass");
    s.cathodeLift = p("cathodelift");

    if constexpr (std::is_same_v<Cell, FittedCell>)
        s.chargeRate = p("chargerate");
    else
        s.panelHz = p("panelhz");

    dsp::ControlPath<Cell, Lanes> path;
    path.prepare(s, cell, row.rate * (fineLoop ? 2.0 : 1.0));
    path.setMode(dsp::Mode::Limit, p(row.mode == dsp::Mode::Limit ? "limitohms" : "compressohms"));
    path.setSidechainGain(p("knob" + std::to_string(row.knob)));

    if constexpr (std::is_same_v<Cell, FittedCell>)
        if (row.first > 0)
            path.fillDeepTrap();

    dsp::OutputResponse<Lanes> response;
    // Without the part that depends on the gain: it is mostly phase, which levels don't show, and its
    // three taps need a higher sample rate than the recordings' to be right above 14 kHz.
    response.prepare({p("coupling")[0], p("rise10")[0], p("rise20")[0], 0.0}, row.rate);
    const Lanes reference = p(row.mode == dsp::Mode::Limit ? "referencelimit" : "reference");
    std::vector<Frames> result(p.count);
    const std::size_t frameSamples = row.frameSamples(), frames = row.count / frameSamples;
    // The first second isn't scored; three when starting in the middle of the programme.
    const std::size_t settling = row.first > 0 ? 300 : fromStart ? 0 : 100;

    for (auto& f : result)
        f.error.reserve(frames);

    ScoringHighpass<Lanes> scoredOut(scoredAboveHz, row.rate);
    ScoringHighpass<double> scoredRecording(scoredAboveHz, row.rate);
    std::vector<Lanes> kept; // the output from the first window on
    const std::size_t keepFrom = row.windowCount > 0 ? static_cast<std::size_t>(row.windows[0]) : 0;

    // The input halfway between the samples. The filter needs `ahead` samples after that point.
    dsp::HalfBand<> between(96);
    constexpr std::size_t ahead = 47;
    const auto input = [&](std::size_t at) { return at < row.first + row.count ? static_cast<double>(row.x[at]) : 0.0; };

    if (fineLoop)
        for (std::size_t n = 0; n < ahead; ++n)
            between.push(input(row.first + n));

    for (std::size_t i = 0; i < frames; ++i)
    {
        double in = 0.0, recorded = 0.0;
        Lanes predicted{};

        for (std::size_t n = 0; n < frameSamples; ++n)
        {
            const std::size_t at = row.first + i * frameSamples + n;
            const double x = row.x[at], y = row.y[at];

            if (fineLoop)
            {
                between.push(input(at + ahead));
                path.process(2.0 * between.odd());
            }

            const Lanes gain = path.process(x), out = response.process(x * gain, gain);

            if (row.windowCount > 0 && at >= keepFrom && at < row.lastWindowEnd())
                kept.push_back(out);

            if (o.render)
                result[0].audio.push_back(static_cast<float>(out[0] * reference[0]));

            in += x * x;

            if (scoredAboveHz > 0.0)
            {
                const Lanes a = scoredOut(out);
                const double b = scoredRecording(y);
                predicted += a * a;
                recorded += b * b;
            }
            else
            {
                predicted += out * out;
                recorded += y * y;
            }
        }

        const double inputDb = db(in / static_cast<double>(frameSamples));
        const std::size_t frame = row.first / frameSamples + i;
        // A frame that isn't scored keeps its place with a NaN, so traces stay aligned in time.
        const bool scored = i >= settling && inputDb > -50.0 &&
                            (row.mask == nullptr || row.mask[frame] > 0.5f);

        for (std::size_t k = 0; k < p.count; ++k)
        {
            auto& f = result[k];
            const double r2 = reference[k] * reference[k];
            f.error.push_back(scored ? db(predicted[k] * r2) - db(recorded) : std::nan(""));

            if (keep)
            {
                f.inputDb.push_back(inputDb);
                f.recordedDb.push_back(db(recorded / r2) - db(in));
                f.modelDb.push_back(db(predicted[k]) - db(in));
            }
        }
    }

    for (std::size_t w = 0; w < row.windowCount; ++w)
    {
        const float* const at = row.windows + 8 * w;
        const auto start = static_cast<std::size_t>(at[0]) - keepFrom, n = static_cast<std::size_t>(at[2]);
        const float* const turns = row.phase + static_cast<std::size_t>(at[1]);

        if (start + n > kept.size())
            break;

        Lanes re[3]{}, im[3]{};

        for (std::size_t i = 0; i < n; ++i)
        {
            const double angle = 2.0 * std::numbers::pi * static_cast<double>(i) / static_cast<double>(n - 1);
            const double blackman = 0.42 - 0.5 * std::cos(angle) + 0.08 * std::cos(2.0 * angle);
            const double c = std::cos(static_cast<double>(turns[i])), d = std::sin(static_cast<double>(turns[i]));
            const double c2 = c * c - d * d, s2 = 2.0 * c * d;
            const Lanes v = blackman * kept[start + i];
            re[0] += v * c, im[0] -= v * d;
            re[1] += v * c2, im[1] -= v * s2;
            re[2] += v * (c * c2 - d * s2), im[2] -= v * (d * c2 + c * s2);
        }

        for (std::size_t k = 0; k < p.count; ++k)
        {
            const std::complex<double> h1{re[0][k], im[0][k]}, turn = h1 / std::abs(h1);
            const std::complex<double> c2 = std::complex<double>{re[1][k], im[1][k]} / std::abs(h1) / (turn * turn);
            const std::complex<double> c3 = std::complex<double>{re[2][k], im[2][k]} / std::abs(h1) / (turn * turn * turn);
            const std::complex<double> r2{at[4], at[5]}, r3{at[6], at[7]};
            // The floors stand for the recording chain's own harmonics, about -80 dB, and the output
            // amplifier's second.
            const auto e3 = 8.7 * (c3 - r3) / (std::abs(r3) + 3.0e-4);
            const auto e2 = 8.7 * secondHarmonic * (c2 - r2) / (std::abs(r2) + 1.0e-3);
            auto& h = result[k].harmonics;
            h.insert(h.end(), {e3.real(), e3.imag()});

            if (secondHarmonic > 0.0)
                h.insert(h.end(), {e2.real(), e2.imag()});
        }
    }

    return result;
}

std::vector<Frames> run(char model, const Row& row, const Bundle& p, const Options& o,
                        bool keep = false)
{
    if (model == 'a')
        return runCell<dsp::SingleStateCell<Lanes>>(row, p, {p("attack"), p("release")}, o, keep);

    if (model == 'b')
    {
        dsp::TwoStageCell<Lanes>::Params c;
        c.attackSeconds = p("attack");
        c.halfReleaseSeconds = p("halfrelease");
        c.memoryShare = p("share");
        c.memoryChargeSeconds = p("charge");
        c.memoryReleaseMinSeconds = p("relmin");
        c.memoryReleaseMaxSeconds = p("relmax");
        c.exposureChargeSeconds = p("exposurecharge");
        c.exposureDecaySeconds = p("exposuredecay");
        return runCell<dsp::TwoStageCell<Lanes>>(row, p, c, o, keep);
    }

    if (model == 'e')
    {
        FittedCell::Params c;
        c.decaySeconds = p("decay");
        c.sensitisation = p("sensitisation");
        c.sensitisationSeconds = p("sensitisationseconds");
        c.ladderDensity = p("ladder");
        c.ladderSlope = p("ladderslope");
        c.ladderSeconds = p("ladderseconds");
        c.capture = p("capture");
        c.middleDensity = p("middledensity");
        c.middleCapture = p("middlecapture");
        c.middleSeconds = p("middleseconds");
        c.deepDensity = p("deepdensity");
        c.deepCapture = p("deepcapture");
        c.deepSeconds = p("deepseconds");
        c.bound = p("bound");
        c.boundHalf = p("boundhalf");
        c.quick = p("quick");
        c.quickSeconds = p("quickseconds");
        return runCell<FittedCell>(row, p, c, o, keep);
    }

    dsp::PhotoconductiveCell<Lanes>::Params c;
    c.decaySeconds = p("decay");
    c.density = p("density");
    c.order = p("order");
    c.attackRatio = p("attackratio");
    c.traps[0] = {p("share1"), p("fill1"), p("empty1")};

    if (model == 'd')
    {
        c.ladderDensity = p("ladder");
        c.ladderSlope = p("ladderslope");
        c.ladderSeconds = p("ladderseconds");
        c.capture = p("capture");
    }
    else
        c.traps[1] = {p("share2"), p("fill2"), p("empty2")};

    return runCell<dsp::PhotoconductiveCell<Lanes>>(row, p, c, o, keep);
}

void parallel(std::size_t jobs, int threads, const std::function<void(std::size_t)>& job)
{
    std::atomic<std::size_t> next{0};
    std::vector<std::thread> pool;

    for (int t = 0; t < threads; ++t)
        pool.emplace_back(
            [&]
            {
                for (std::size_t i; (i = next++) < jobs;)
                    job(i);
            });

    for (auto& t : pool)
        t.join();
}

double huber(double e)
{
    const double a = std::abs(e);
    return a <= huberDb ? e * e : huberDb * (2.0 * a - huberDb);
}

/** Every row weighs the same, however many of its frames are scored. */
double rowLoss(const Frames& f)
{
    double sum = 0.0;
    std::size_t n = 0;

    for (const double e : f.error)
        if (std::isfinite(e))
            sum += huber(e), ++n;

    double waves = 0.0;

    for (const double e : f.harmonics)
        waves += harmonicWeight * huber(e) / static_cast<double>(f.harmonics.size());

    return waves + (n > 0 ? sum / static_cast<double>(n) : 0.0);
}

/** Up to eight candidates over every row: the mean row loss of each, and all their frames. */
struct Trial
{
    std::vector<double> loss;                ///< [candidate]
    std::vector<std::vector<Frames>> frames; ///< [row][candidate]
};

Trial tryAll(char model, const std::vector<Row>& rows, const std::vector<Parameters>& candidates,
             const Options& o, int threads, bool keep = false)
{
    Trial t{std::vector<double>(candidates.size(), 0.0), std::vector<std::vector<Frames>>(rows.size())};
    parallel(rows.size(), threads, [&](std::size_t r)
             { t.frames[r] = run(model, rows[r], {candidates.data(), candidates.size(), rows[r].unit}, o, keep); });

    for (const auto& row : t.frames)
        for (std::size_t k = 0; k < candidates.size(); ++k)
            t.loss[k] += rowLoss(row[k]) / static_cast<double>(rows.size());

    return t;
}

/** Solves A x = b for a symmetric positive definite A (Cholesky). False if it isn't. */
bool solve(std::vector<std::vector<double>> a, std::vector<double>& b)
{
    const std::size_t n = b.size();

    for (std::size_t j = 0; j < n; ++j)
    {
        for (std::size_t k = 0; k < j; ++k)
            a[j][j] -= a[j][k] * a[j][k];

        if (!(a[j][j] > 0.0))
            return false;

        a[j][j] = std::sqrt(a[j][j]);

        for (std::size_t i = j + 1; i < n; ++i)
        {
            for (std::size_t k = 0; k < j; ++k)
                a[i][j] -= a[i][k] * a[j][k];

            a[i][j] /= a[j][j];
        }
    }

    for (std::size_t i = 0; i < n; ++i)
    {
        for (std::size_t k = 0; k < i; ++k)
            b[i] -= a[i][k] * b[k];

        b[i] /= a[i][i];
    }

    for (std::size_t i = n; i-- > 0;)
    {
        for (std::size_t k = i + 1; k < n; ++k)
            b[i] -= a[k][i] * b[k];

        b[i] /= a[i][i];
    }

    return true;
}

void levenbergMarquardt(char model, const std::vector<Row>& rows, Parameters& ps, const Options& o,
                        int iterations, int threads)
{
    std::vector<std::size_t> active;

    for (std::size_t i = 0; i < ps.size(); ++i)
    {
        const bool used = std::any_of(rows.begin(), rows.end(),
                                      [&](const Row& r) { return r.uses(ps[i]); });

        if (!ps[i].frozen && used)
            active.push_back(i);
    }

    const std::size_t n = active.size();
    double damping = 1.0e-2;
    std::vector<Frames> base;
    auto start = tryAll(model, rows, {ps}, o, threads);
    double current = start.loss[0];

    for (auto& row : start.frames)
        base.push_back(std::move(row[0]));

    std::printf("start: loss %.5f (robust RMS %.4f dB), %zu free parameters\n", current,
                std::sqrt(current), n);
    int stalled = 0;

    for (int iteration = 1; iteration <= iterations && stalled < 3; ++iteration)
    {
        constexpr double step = 0.01; // of a natural logarithm: 1 %
        // Each job is one row and up to eight parameters, each nudged on its own.
        struct Job
        {
            std::size_t row;
            std::vector<std::size_t> which;
        };

        std::vector<Job> jobs;

        for (std::size_t r = 0; r < rows.size(); ++r)
            for (std::size_t a = 0, open = 0; a < n; ++a)
                if (rows[r].uses(ps[active[a]]))
                {
                    if (open++ % lanes == 0)
                        jobs.push_back({r, {}});

                    jobs.back().which.push_back(a);
                }

        std::vector<std::vector<Frames>> shifted(n, std::vector<Frames>(rows.size()));
        parallel(jobs.size(), threads,
                 [&](std::size_t j)
                 {
                     std::vector<Parameters> q(jobs[j].which.size(), ps);

                     for (std::size_t k = 0; k < q.size(); ++k)
                         q[k][active[jobs[j].which[k]]].value *= std::exp(step);

                     auto f = run(model, rows[jobs[j].row], {q.data(), q.size(), rows[jobs[j].row].unit}, o);

                     for (std::size_t k = 0; k < q.size(); ++k)
                         shifted[jobs[j].which[k]][jobs[j].row] = std::move(f[k]);
                 });

        std::vector<std::vector<double>> normal(n, std::vector<double>(n, 0.0));
        std::vector<double> gradient(n, 0.0);

        const auto add = [&](const std::vector<std::size_t>& here, const std::vector<double>& d, double w, double e)
        {
            for (std::size_t a = 0; a < here.size(); ++a)
            {
                gradient[here[a]] -= w * d[a] * e;

                for (std::size_t b = 0; b <= a; ++b)
                    normal[here[a]][here[b]] += w * d[a] * d[b];
            }
        };

        for (std::size_t r = 0; r < rows.size(); ++r)
        {
            std::vector<std::size_t> here;

            for (std::size_t a = 0; a < n; ++a)
                if (!shifted[a][r].error.empty())
                    here.push_back(a);

            const auto& e = base[r].error;
            const auto scored = static_cast<double>(
                std::count_if(e.begin(), e.end(), [](double v) { return std::isfinite(v); }));
            std::vector<double> d(here.size());

            for (std::size_t i = 0; i < e.size(); ++i)
            {
                if (!std::isfinite(e[i]))
                    continue;

                const double w = std::min(1.0, huberDb / std::max(std::abs(e[i]), 1e-12)) / scored;

                for (std::size_t a = 0; a < here.size(); ++a)
                    d[a] = (shifted[here[a]][r].error[i] - e[i]) / step;

                add(here, d, w, e[i]);
            }

            const auto& h = base[r].harmonics;

            for (std::size_t i = 0; i < h.size() && harmonicWeight > 0.0; ++i)
            {
                const double w = harmonicWeight * std::min(1.0, huberDb / std::max(std::abs(h[i]), 1e-12)) /
                                 static_cast<double>(h.size());

                for (std::size_t a = 0; a < here.size(); ++a)
                    d[a] = (shifted[here[a]][r].harmonics[i] - h[i]) / step;

                add(here, d, w, h[i]);
            }
        }

        for (std::size_t a = 0; a < n; ++a)
            for (std::size_t b = 0; b < a; ++b)
                normal[b][a] = normal[a][b];

        // Eight dampings at once; the best one wins if it improves on where we are.
        bool improved = false;

        for (int attempt = 0; attempt < 2 && !improved; ++attempt)
        {
            std::vector<Parameters> candidates;
            std::vector<double> dampings;

            for (std::size_t k = 0; k < lanes; ++k)
            {
                const double d = damping * std::pow(10.0, 1.0 * static_cast<double>(k) - 3.0 + 6.0 * attempt);
                auto damped = normal;

                for (std::size_t a = 0; a < n; ++a)
                    damped[a][a] += d * (normal[a][a] + 1.0e-4);

                auto move = gradient;

                if (!solve(damped, move))
                    continue;

                auto q = ps;

                for (std::size_t a = 0; a < n; ++a)
                {
                    auto& p = q[active[a]];
                    p.value = std::clamp(p.value * std::exp(std::clamp(move[a], -1.0, 1.0)), p.low,
                                         p.high);
                }

                candidates.push_back(std::move(q));
                dampings.push_back(d);
            }

            if (candidates.empty())
                continue;

            auto t = tryAll(model, rows, candidates, o, threads);
            const auto best = static_cast<std::size_t>(
                std::distance(t.loss.begin(), std::min_element(t.loss.begin(), t.loss.end())));

            if (t.loss[best] < current)
            {
                stalled = (current - t.loss[best]) < 1.0e-4 * current ? stalled + 1 : 0;
                current = t.loss[best];
                ps = candidates[best];
                damping = std::clamp(dampings[best], 1.0e-7, 1.0e3);
                improved = true;

                for (std::size_t r = 0; r < rows.size(); ++r)
                    base[r] = std::move(t.frames[r][best]);
            }
        }

        std::printf("%3d: robust RMS %.4f dB, damping %.1e\n", iteration, std::sqrt(current),
                    damping);
        std::fflush(stdout);

        if (!improved)
            break;
    }
}

struct Score
{
    double squares = 0.0, sum = 0.0;
    std::vector<double> absolute;

    void add(double e)
    {
        squares += e * e;
        sum += e;
        absolute.push_back(std::abs(e));
    }

    std::string text()
    {
        if (absolute.empty())
            return "no frames";

        std::sort(absolute.begin(), absolute.end());
        const auto n = absolute.size();
        char line[160];
        std::snprintf(line, sizeof line, "RMS %6.3f  mean %+6.3f  median %6.3f  95%% %6.3f  max %6.2f",
                      std::sqrt(squares / static_cast<double>(n)), sum / static_cast<double>(n),
                      absolute[n / 2], absolute[n * 95 / 100], absolute.back());
        return line;
    }
};
} // namespace

int main(int argc, char** argv)
try
{
    if (argc < 4)
    {
        std::puts("usage: leveler-fit <data/converted> <a|b|c|d|e> <fit|eval> [options]");
        return 2;
    }

    const std::string root = argv[1];
    const char model = argv[2][0];
    const bool fitting = std::string(argv[3]) == "fit";
    std::string split = "train", save, trace, renderPath, gainsPath, recordedPath, maskName = "mask.npy", which = "all";
    double from = 0.0, seconds = 0.0, limitValue = 1.0;
    int iterations = 25, threads = 14;
    bool onlyHeldOut = false, interpolate = false;
    std::set<int> heldOut, alsoHeldOut;
    std::vector<std::vector<std::string>> also;
    double mainRate = 48000.0;
    int mainUnit = 1;
    std::vector<std::pair<std::string, double>> settings, fromFile;
    std::set<std::string> frozen, freed, ownNames;

    const auto list = [](const std::string& text)
    {
        std::vector<std::string> items;
        std::stringstream s(text);

        for (std::string item; std::getline(s, item, ',');)
            items.push_back(item);

        return items;
    };

    for (int i = 4; i < argc; ++i)
    {
        const std::string option = argv[i];

        if (option == "--only-held-out")
        {
            onlyHeldOut = true;
            continue;
        }

        if (option == "--from-start")
        {
            fromStart = true;
            continue;
        }

        if (option == "--fine")
        {
            fineLoop = true;
            continue;
        }

        if (option == "--interpolate-knobs")
        {
            interpolate = true;
            continue;
        }

        if (i + 1 >= argc)
            throw std::runtime_error(option + " needs a value");

        const std::string value = argv[++i];

        if (option == "--split") split = value;
        else if (option == "--from") from = std::stod(value);
        else if (option == "--seconds") seconds = std::stod(value);
        else if (option == "--iterations") iterations = std::stoi(value);
        else if (option == "--threads") threads = std::stoi(value);
        else if (option == "--limit-value") limitValue = std::stod(value);
        else if (option == "--rows") which = value;
        else if (option == "--save") save = value;
        else if (option == "--trace") trace = value;
        else if (option == "--render") renderPath = value;
        else if (option == "--gains") gainsPath = value;
        else if (option == "--recorded") recordedPath = value;
        else if (option == "--above") scoredAboveHz = std::stod(value);
        else if (option == "--mask") maskName = value;
        else if (option == "--rate")
        {
            mainRate = std::stod(value);
        }
        else if (option == "--own")
            for (const auto& k : list(value)) ownNames.insert(k);
        else if (option == "--harmonics") harmonicWeight = std::stod(value);
        else if (option == "--second") secondHarmonic = std::stod(value);
        else if (option == "--unit") mainUnit = std::stoi(value);
        else if (option == "--also")
        {
            also.push_back(list(value));

            if (also.back().size() != 6)
                throw std::runtime_error("--also needs ROOT,SPLIT,HZ,MASK,FROM,SECONDS");
        }
        else if (option == "--also-hold-out")
            for (const auto& k : list(value)) alsoHeldOut.insert(std::stoi(k));
        else if (option == "--hold-out")
            for (const auto& k : list(value)) heldOut.insert(std::stoi(k));
        else if (option == "--freeze")
            for (const auto& k : list(value)) frozen.insert(k);
        else if (option == "--free")
            for (const auto& k : list(value)) freed.insert(k);
        else if (option == "--set")
            settings.emplace_back(value.substr(0, value.find('=')),
                                  std::stod(value.substr(value.find('=') + 1)));
        else if (option == "--params")
        {
            std::ifstream file(value);
            std::string name;

            // A file may come from another cell model: its cell parameters are skipped, with a note.
            for (double v; file >> name >> v;)
                fromFile.emplace_back(name, v);
        }
        else throw std::runtime_error("unknown option " + option);
    }

    // One set of recordings, kept open while the rows point into it
    struct Source
    {
        explicit Source(const std::string& folder)
            : x(folder + "/x.npy"), y(folder + "/y.npy"), z(folder + "/z.npy")
        {
        }

        Npy x, y, z;
        std::unique_ptr<Npy> mask;
    };

    std::vector<std::unique_ptr<Source>> sources;
    std::vector<Row> rows;
    std::array<int, 2> knobs{};

    const auto open = [&](const std::string& folder, double rate, const std::string& maskFile,
                          double start, double length, int unit, const std::set<int>& leaveOut, bool only)
    {
        if (rate < 100.0 || std::fmod(rate, 100.0) != 0.0)
            throw std::runtime_error("the sample rate must be a multiple of 100");

        sources.push_back(std::make_unique<Source>(folder));
        auto& s = *sources.back();

        if (const auto path = folder + "/" + maskFile; std::ifstream(path).good())
        {
            s.mask = std::make_unique<Npy>(path);

            if (s.mask->columns < s.x.columns / static_cast<std::size_t>(rate / 100.0) ||
                (s.mask->rows != 1 && s.mask->rows != s.z.rows))
                throw std::runtime_error(maskFile + " doesn't fit the recordings");
        }
        else if (maskFile != "mask.npy")
            throw std::runtime_error("no " + path);

        // z column 0 is Peak Reduction and column 1 the mode switch (survey.py checks this).
        std::set<float> positions;

        for (std::size_t r = 0; r < s.z.rows; ++r)
            positions.insert(s.z.row(r)[0]);

        knobs[static_cast<std::size_t>(unit - 1)] = static_cast<int>(positions.size());
        const auto first = static_cast<std::size_t>(start * rate);

        if (first >= s.x.columns)
            throw std::runtime_error("the start lies beyond the end of the recordings");

        auto count = s.x.columns - first;

        if (length > 0.0)
            count = std::min(count, static_cast<std::size_t>(length * rate));

        for (std::size_t r = 0; r < s.z.rows; ++r)
        {
            const auto knob = static_cast<int>(
                std::distance(positions.begin(), positions.find(s.z.row(r)[0])));
            const auto mode = std::abs(s.z.row(r)[1] - limitValue) < 0.25 ? dsp::Mode::Limit
                                                                          : dsp::Mode::Compress;

            if ((which == "compress" && mode != dsp::Mode::Compress) ||
                (which == "limit" && mode != dsp::Mode::Limit) ||
                ((fitting || only) && leaveOut.count(knob) != (only ? 1u : 0u)))
                continue;

            rows.push_back({r, knob, mode, s.x.row(r), s.y.row(r),
                            s.mask == nullptr ? nullptr : s.mask->row(s.mask->rows == 1 ? 0 : r),
                            rate, first, count, unit});
        }
    };

    if (mainUnit != 1 && (mainUnit != 2 || !also.empty()))
        throw std::runtime_error("--unit is 1 or 2, and can't be 2 together with --also");

    open(root + "/" + split, mainRate, maskName, from, seconds, mainUnit, heldOut, onlyHeldOut);

    std::unique_ptr<Npy> phases, windows;

    if (harmonicWeight > 0.0)
    {
        phases = std::make_unique<Npy>(root + "/" + split + "/sweep_phase.npy");
        windows = std::make_unique<Npy>(root + "/" + split + "/harmonics.npy");

        for (auto& row : rows)
        {
            row.phase = phases->row(row.index);
            row.windows = windows->row(row.index);
            row.windowCount = windows->columns / 8;
        }
    }

    for (const auto& a : also)
        open(a[0] + "/" + a[1], std::stod(a[2]), a[3], std::stod(a[4]), std::stod(a[5]), 2,
             alsoHeldOut, false);

    const int mainKnobs = knobs[static_cast<std::size_t>(mainUnit - 1)];
    const std::size_t mainRows = sources.front()->z.rows;
    Options o;
    auto ps = makeParameters(model, knobs);

    for (const auto& p : fromFile)
        if (p.first.starts_with("u2.") && p.first != "u2.reference" &&
            p.first != "u2.referencelimit" && !p.first.starts_with("u2.knob"))
            ownNames.insert(p.first.substr(3));

    // A constant of the second unit's own starts at the shared value, unless the file has one.
    for (const auto& name : ownNames)
    {
        if (knobs[1] == 0)
            break;

        const auto p = std::find_if(ps.begin(), ps.end(), [&](const Parameter& q) { return q.name == name; });

        if (p == ps.end())
            throw std::runtime_error("no parameter " + name);

        auto own = *p;
        p->unit = 1;
        own.unit = 2;
        own.name = "u2." + name;

        for (const auto& [n, v] : fromFile)
            if (n == name)
                own.value = v;

        ps.push_back(own);
    }

    for (const auto& [name, value] : fromFile)
        if (const auto p = std::find_if(ps.begin(), ps.end(),
                                        [&, n = name](const Parameter& q) { return q.name == n; });
            p != ps.end())
            p->value = value;
        else
            std::printf("skipped %s: not in this model\n", name.c_str());

    for (const auto& [name, value] : settings)
    {
        const auto p = std::find_if(ps.begin(), ps.end(), [&, n = name](const Parameter& q) { return q.name == n; });

        if (p == ps.end())
            throw std::runtime_error("no parameter " + name);

        p->value = value;
    }

    for (auto& p : ps)
        p.frozen = (p.frozen && freed.count(p.name) == 0) || frozen.count(p.name) > 0 || (p.knob >= 0 && frozen.count("knobs") > 0);

    // A held-out position's sidechain gain from its fitted neighbours: a cubic through the two on
    // either side (fewer at the ends), in the logarithm. Positions 0 and 1 never compress, so their
    // gains mean nothing and aren't used.
    if (interpolate)
        for (const int k : heldOut)
        {
            std::vector<int> near;

            for (int j = 2; j < mainKnobs; ++j)
                if (heldOut.count(j) == 0)
                    near.push_back(j);

            std::stable_sort(near.begin(), near.end(),
                             [&](int a, int b) { return std::abs(a - k) < std::abs(b - k); });
            near.resize(std::min<std::size_t>(near.size(), 4));
            double sum = 0.0;

            for (const int a : near)
            {
                double w = 1.0;

                for (const int b : near)
                    if (a != b)
                        w *= static_cast<double>(k - b) / (a - b);

                sum += w * std::log(get(ps, prefix(mainUnit) + "knob" + std::to_string(a)));
            }

            for (auto& p : ps)
                if (p.knob == k && p.unit == mainUnit)
                    p.value = std::exp(sum);
        }

    if (fitting)
        levenbergMarquardt(model, rows, ps, o, iterations, threads);

    for (const auto& p : ps)
        std::printf("%s=%.6g ", p.name.c_str(), p.value);

    std::puts("");

    if (!save.empty())
    {
        std::ofstream file(save);
        file.precision(12);

        for (const auto& p : ps)
            file << p.name << ' ' << p.value << '\n';
    }

    o.render = !renderPath.empty();
    auto last = tryAll(model, rows, {ps}, o, threads, true);
    std::vector<Frames> frames;

    for (auto& row : last.frames)
        frames.push_back(std::move(row[0]));

    if (o.render)
    {
        if (rows.size() != mainRows)
            throw std::runtime_error("--render needs every row");

        std::vector<std::vector<float>> audio;

        for (auto& f : frames)
            audio.push_back(std::move(f.audio));

        writeNpy(renderPath, audio);
    }

    const auto writeLevels = [&](const std::string& path, std::vector<double> Frames::* what)
    {
        std::vector<std::vector<float>> levels;

        for (const auto& f : frames)
            levels.emplace_back((f.*what).begin(), (f.*what).end());

        writeNpy(path, levels);
    };

    if (!gainsPath.empty())
        writeLevels(gainsPath, &Frames::modelDb);

    if (!recordedPath.empty())
        writeLevels(recordedPath, &Frames::recordedDb);

    Score total, byMode[2];

    for (std::size_t i = 0; i < rows.size(); ++i)
    {
        Score s;
        double deepest = 0.0;

        for (std::size_t f = 0; f < frames[i].error.size(); ++f)
            if (const double e = frames[i].error[f]; std::isfinite(e))
            {
                s.add(e);
                total.add(e);
                byMode[rows[i].mode == dsp::Mode::Limit].add(e);
                deepest = std::min(deepest, frames[i].recordedDb[f]);
            }

        std::printf("%srow %2zu %-8s knob %d  %s  deepest %.1f dB\n", prefix(rows[i].unit).c_str(), rows[i].index,
                    rows[i].mode == dsp::Mode::Limit ? "limit" : "compress", rows[i].knob,
                    s.text().c_str(), deepest);

        if (!trace.empty())
        {
            std::ofstream file(trace + "/" + split + "_" + prefix(rows[i].unit) + std::to_string(rows[i].index) + ".csv");
            file << "seconds,input_db,recorded_gain_db,model_gain_db\n";

            for (std::size_t f = 0; f < frames[i].error.size(); ++f)
                file << static_cast<double>(rows[i].first) / rows[i].rate + 0.01 * static_cast<double>(f) << ',' << frames[i].inputDb[f] << ','
                     << frames[i].recordedDb[f] << ',' << frames[i].modelDb[f] << '\n';
        }
    }

    if (harmonicWeight > 0.0)
        for (std::size_t i = 0; i < rows.size(); ++i)
            if (const auto& h = frames[i].harmonics; !h.empty())
            {
                double sum = 0.0;

                for (const double e : h)
                    sum += e * e;

                std::printf("harmonics %-8s knob %2d  %6.2f\n", rows[i].mode == dsp::Mode::Limit ? "limit" : "compress",
                            rows[i].knob, std::sqrt(2.0 * sum / static_cast<double>(h.size())));
            }

    std::printf("compress      %s\nlimit         %s\nall           %s\n", byMode[0].text().c_str(),
                byMode[1].text().c_str(), total.text().c_str());
}
catch (const std::exception& e)
{
    std::fprintf(stderr, "error: %s\n", e.what());
    return 1;
}
