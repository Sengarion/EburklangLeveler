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
// Usage: leveler-fit <data/converted> <model a|b|c|d> <fit|eval> [options]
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
//   --gains FILE            write the model's gain per 10 ms frame in dB as .npy, rows as run
//   --interpolate-knobs     give the held-out positions the gain their neighbours suggest
//
// Eight parameter sets run side by side (dsp::Lanes), so a Jacobian costs about an eighth.

#include "Npy.h"
#include "dsp/ControlPath.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <functional>
#include <iostream>
#include <memory>
#include <set>
#include <sstream>
#include <thread>
#include <vector>

namespace dsp = lustreleveler::dsp;

namespace
{
double sampleRate = 48000.0;    // --rate; set once, before anything runs
std::size_t frameSamples = 480; // 10 ms
constexpr double huberDb = 2.0;

struct Parameter
{
    std::string name;
    double value;
    double low, high;
    bool frozen = false;
    int knob = -1; ///< Peak Reduction index this value belongs to; -1 = every row
};

using Parameters = std::vector<Parameter>;

double get(const Parameters& ps, const std::string& name)
{
    for (const auto& p : ps)
        if (p.name == name)
            return p.value;

    throw std::runtime_error("no parameter " + name);
}

Parameters makeParameters(char model, int knobs)
{
    // The light law's steepness is a unit, not a parameter: scaling the drive (every knob gain and
    // the driver limit) by k is the same as dividing it by sqrt(k). It stays at 8.
    Parameters ps{{"reference", 0.6766, 0.05, 20.0, true}, // output / input at Peak Reduction 0
                  {"referencelimit", 0.6711, 0.05, 20.0, true},
                  {"limitohms", 2700.0, 10.0, 50000.0, true}, // R7; --free limitohms fits it
                  {"scale", 100.0, 0.5, 1.0e5},
                  {"driver", 1000.0, 1.0, 1.0e6},
                  {"highpass", 10.0, 0.01, 1000.0},
                  {"shelfhz", 1000.0, 50.0, 20000.0},
                  {"shelfgain", 0.8, 0.02, 20.0},
                  {"lowpass", 15000.0, 500.0, 200000.0},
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

    if (model == 'd') // C with the slow second trap replaced by the ladder of saturating traps
    {
        std::erase_if(ps, [](const Parameter& p)
                      { return p.name == "share2" || p.name == "fill2" || p.name == "empty2"; });
        ps.insert(ps.end(), {{"ladder", 0.05, 1e-5, 10.0},
                             {"ladderslope", 0.7, 0.01, 10.0},
                             {"ladderseconds", 0.1, 0.005, 5.0},
                             {"capture", 5.0, 1e-3, 1e5}});
    }

    for (int k = 0; k < knobs; ++k)
        ps.push_back({"knob" + std::to_string(k), k < 2 ? 0.01 : 0.9 * std::pow(10.0, 0.35 * k), 1e-3,
                      1e7, false, k});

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
};

struct Frames
{
    std::vector<double> error;     ///< predicted minus recorded, dB
    std::vector<double> inputDb, recordedDb, modelDb;
    std::vector<float> audio;
};

struct Options
{
    std::size_t first = 0, count = 0;
    bool render = false;
};

using Lanes = dsp::Lanes;
constexpr std::size_t lanes = dsp::laneCount;

/** Eight parameter sets as one: value(name)[k] is set k's. Missing sets repeat the last one. */
struct Bundle
{
    const Parameters* sets;
    std::size_t count;

    Lanes operator()(const std::string& name) const
    {
        Lanes v{};

        for (std::size_t k = 0; k < lanes; ++k)
            v[k] = get(sets[std::min(k, count - 1)], name);

        return v;
    }
};

double db(double power)
{
    return 10.0 * std::log10(std::max(power, 1.0e-20));
}

/** Runs up to eight parameter sets over one row. */
template <typename Cell>
std::vector<Frames> runCell(const Row& row, const Bundle& p, const typename Cell::Params& cell,
                            const Options& o, bool keep)
{
    dsp::SidechainParams<Lanes> s;
    s.scale = p("scale");
    s.driverLimit = p("driver");
    s.highpassHz = p("highpass");
    s.shelfHz = p("shelfhz");
    s.shelfGain = p("shelfgain");
    s.lowpassHz = p("lowpass");
    s.panelHz = p("panelhz");

    dsp::ControlPath<Cell, Lanes> path;
    path.prepare(s, cell, sampleRate);
    path.setMode(row.mode, p("limitohms"));
    path.setSidechainGain(p("knob" + std::to_string(row.knob)));
    const Lanes reference = p(row.mode == dsp::Mode::Limit ? "referencelimit" : "reference");
    std::vector<Frames> result(p.count);
    const std::size_t frames = o.count / frameSamples;

    for (auto& f : result)
        f.error.reserve(frames);

    for (std::size_t i = 0; i < frames; ++i)
    {
        double in = 0.0, recorded = 0.0;
        Lanes predicted{};

        for (std::size_t n = 0; n < frameSamples; ++n)
        {
            const std::size_t at = o.first + i * frameSamples + n;
            const double x = row.x[at], y = row.y[at];
            const Lanes out = x * path.process(x);

            if (o.render)
                result[0].audio.push_back(static_cast<float>(out[0] * reference[0]));

            in += x * x;
            predicted += out * out;
            recorded += y * y;
        }

        const double inputDb = db(in / static_cast<double>(frameSamples));
        const std::size_t frame = o.first / frameSamples + i;
        // A frame that isn't scored keeps its place with a NaN, so traces stay aligned in time.
        const bool scored = i >= 100 && inputDb > -50.0 &&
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

    return n > 0 ? sum / static_cast<double>(n) : 0.0;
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
             { t.frames[r] = run(model, rows[r], {candidates.data(), candidates.size()}, o, keep); });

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
        const bool used = ps[i].knob < 0 || std::any_of(rows.begin(), rows.end(), [&](const Row& r)
                                                        { return r.knob == ps[i].knob; });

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
                if (ps[active[a]].knob < 0 || ps[active[a]].knob == rows[r].knob)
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

                     auto f = run(model, rows[jobs[j].row], {q.data(), q.size()}, o);

                     for (std::size_t k = 0; k < q.size(); ++k)
                         shifted[jobs[j].which[k]][jobs[j].row] = std::move(f[k]);
                 });

        std::vector<std::vector<double>> normal(n, std::vector<double>(n, 0.0));
        std::vector<double> gradient(n, 0.0);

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

                for (std::size_t a = 0; a < here.size(); ++a)
                {
                    gradient[here[a]] -= w * d[a] * e[i];

                    for (std::size_t b = 0; b <= a; ++b)
                        normal[here[a]][here[b]] += w * d[a] * d[b];
                }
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
        std::puts("usage: leveler-fit <data/converted> <a|b|c|d> <fit|eval> [options]");
        return 2;
    }

    const std::string root = argv[1];
    const char model = argv[2][0];
    const bool fitting = std::string(argv[3]) == "fit";
    std::string split = "train", save, trace, renderPath, gainsPath, maskName = "mask.npy", which = "all";
    double from = 0.0, seconds = 0.0, limitValue = 1.0;
    int iterations = 25, threads = 14;
    bool onlyHeldOut = false, interpolate = false;
    std::set<int> heldOut;
    std::vector<std::pair<std::string, double>> settings, fromFile;
    std::set<std::string> frozen, freed;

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
        else if (option == "--mask") maskName = value;
        else if (option == "--rate")
        {
            sampleRate = std::stod(value);
            frameSamples = static_cast<std::size_t>(sampleRate / 100.0);

            if (frameSamples == 0 || static_cast<double>(frameSamples) * 100.0 != sampleRate)
                throw std::runtime_error("--rate must be a multiple of 100");
        }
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

    const Npy x(root + "/" + split + "/x.npy"), y(root + "/" + split + "/y.npy"),
        z(root + "/" + split + "/z.npy");

    // z column 0 is Peak Reduction (0 to 10) and column 1 the mode switch (survey.py checks this).
    std::set<float> positions;

    for (std::size_t r = 0; r < z.rows; ++r)
        positions.insert(z.row(r)[0]);

    std::vector<Row> rows;

    for (std::size_t r = 0; r < z.rows; ++r)
    {
        const auto knob = static_cast<int>(
            std::distance(positions.begin(), positions.find(z.row(r)[0])));
        const auto mode = std::abs(z.row(r)[1] - limitValue) < 0.25 ? dsp::Mode::Limit
                                                                    : dsp::Mode::Compress;

        if ((which == "compress" && mode != dsp::Mode::Compress) ||
            (which == "limit" && mode != dsp::Mode::Limit) ||
            ((fitting || onlyHeldOut) && heldOut.count(knob) != (onlyHeldOut ? 1u : 0u)))
            continue;

        rows.push_back({r, knob, mode, x.row(r), y.row(r), nullptr});
    }

    Options o;
    o.first = static_cast<std::size_t>(from * sampleRate);
    o.count = x.columns - o.first;

    if (seconds > 0.0)
        o.count = std::min(o.count, static_cast<std::size_t>(seconds * sampleRate));

    std::unique_ptr<Npy> mask;

    if (const auto path = root + "/" + split + "/" + maskName; std::ifstream(path).good())
    {
        mask = std::make_unique<Npy>(path);

        if (mask->columns < x.columns / frameSamples || (mask->rows != 1 && mask->rows != z.rows))
            throw std::runtime_error(maskName + " doesn't fit the recordings");

        for (auto& row : rows)
            row.mask = mask->row(mask->rows == 1 ? 0 : row.index);
    }
    else if (maskName != "mask.npy")
        throw std::runtime_error("no " + path);

    auto ps = makeParameters(model, static_cast<int>(positions.size()));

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

            for (int j = 2; j < static_cast<int>(positions.size()); ++j)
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

                sum += w * std::log(get(ps, "knob" + std::to_string(a)));
            }

            for (auto& p : ps)
                if (p.knob == k)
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
        if (rows.size() != z.rows)
            throw std::runtime_error("--render needs every row");

        std::vector<std::vector<float>> audio;

        for (auto& f : frames)
            audio.push_back(std::move(f.audio));

        writeNpy(renderPath, audio);
    }

    if (!gainsPath.empty())
    {
        std::vector<std::vector<float>> gains;

        for (const auto& f : frames)
            gains.emplace_back(f.modelDb.begin(), f.modelDb.end());

        writeNpy(gainsPath, gains);
    }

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

        std::printf("row %2zu %-8s knob %d  %s  deepest %.1f dB\n", rows[i].index,
                    rows[i].mode == dsp::Mode::Limit ? "limit" : "compress", rows[i].knob,
                    s.text().c_str(), deepest);

        if (!trace.empty())
        {
            std::ofstream file(trace + "/" + split + "_" + std::to_string(rows[i].index) + ".csv");
            file << "seconds,input_db,recorded_gain_db,model_gain_db\n";

            for (std::size_t f = 0; f < frames[i].error.size(); ++f)
                file << from + 0.01 * static_cast<double>(f) << ',' << frames[i].inputDb[f] << ','
                     << frames[i].recordedDb[f] << ',' << frames[i].modelDb[f] << '\n';
        }
    }

    std::printf("compress      %s\nlimit         %s\nall           %s\n", byMode[0].text().c_str(),
                byMode[1].text().c_str(), total.text().c_str());
}
catch (const std::exception& e)
{
    std::fprintf(stderr, "error: %s\n", e.what());
    return 1;
}
