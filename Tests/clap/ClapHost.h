// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

// The least a CLAP host can be: loads the plugin's file, sends events and processes blocks.

#include <clap/clap.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#ifdef _WIN32
    #define NOMINMAX
    #define WIN32_LEAN_AND_MEAN
    #include <windows.h>
#else
    #include <dlfcn.h>
#endif

namespace claphost
{
/** The build's own file, or the one named by EBURKLANGLEVELER_CLAP (on macOS the bundle), to compare versions. */
inline std::filesystem::path pluginFile()
{
    const char* const other = std::getenv("EBURKLANGLEVELER_CLAP");
    std::filesystem::path path = other != nullptr ? other : EBURKLANGLEVELER_CLAP_FILE;

    if (std::filesystem::is_directory(path / "Contents" / "MacOS"))
        path = std::filesystem::directory_iterator(path / "Contents" / "MacOS")->path();

    return path;
}

/** Loaded once and kept: JUCE doesn't expect to be unloaded and loaded again. */
inline const clap_plugin_factory& factory()
{
    static const clap_plugin_factory* const found = []
    {
        const auto path = pluginFile();
#ifdef _WIN32
        const auto library = LoadLibraryW(path.c_str());
        const auto symbol = library != nullptr ? reinterpret_cast<const void*>(GetProcAddress(library, "clap_entry")) : nullptr;
#else
        void* const library = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
        const void* const symbol = library != nullptr ? dlsym(library, "clap_entry") : nullptr;
#endif
        const auto* const entry = static_cast<const clap_plugin_entry*>(symbol);

        // On macOS the entry wants the bundle, three levels above its program.
        auto whole = path;
        if (path.parent_path().filename() == "MacOS")
            whole = path.parent_path().parent_path().parent_path();

        if (entry == nullptr || !entry->init(whole.string().c_str()))
            throw std::runtime_error("cannot load " + path.string());

        return static_cast<const clap_plugin_factory*>(entry->get_factory(CLAP_PLUGIN_FACTORY_ID));
    }();

    return *found;
}

/** A parameter's new value at a sample, counted from the start of the render. */
struct Change
{
    int time;
    std::string parameter;
    double value; ///< as the host sees it: a dial from 0 to 1, a switch by its number
};

using Audio = std::array<std::vector<float>, 2>;

class Plugin
{
public:
    /** `before`: values the host sends before it activates the plugin. */
    explicit Plugin(double sampleRate, int longestBlock, const std::vector<Change>& before = {})
    {
        host.clap_version = CLAP_VERSION;
        host.name = "Eburklang test host";
        host.vendor = host.url = "";
        host.version = "1";
        host.get_extension = [](const clap_host*, const char*) -> const void* { return nullptr; };
        host.request_restart = host.request_process = host.request_callback = [](const clap_host*) {};

        plugin = factory().create_plugin(&factory(), &host, factory().get_plugin_descriptor(&factory(), 0)->id);

        if (plugin == nullptr || !plugin->init(plugin))
            throw std::runtime_error("cannot make the plugin");

        const auto* const params = static_cast<const clap_plugin_params*>(plugin->get_extension(plugin, CLAP_EXT_PARAMS));

        for (std::uint32_t i = 0; i < params->count(plugin); ++i)
            if (clap_param_info info{}; params->get_info(plugin, i, &info))
                parameters.push_back(info);

        if (!before.empty())
        {
            std::vector<clap_event_param_value> events;

            for (const auto& change : before)
                events.push_back(event(change, change.time));

            const auto in = listOf(events);
            params->flush(plugin, &in, &nowhere);
        }

        if (!plugin->activate(plugin, sampleRate, 1, static_cast<std::uint32_t>(longestBlock)) || !plugin->start_processing(plugin))
            throw std::runtime_error("cannot start the plugin");
    }

    ~Plugin()
    {
        plugin->stop_processing(plugin);
        plugin->deactivate(plugin);
        plugin->destroy(plugin);
    }

    Plugin(const Plugin&) = delete;
    Plugin& operator=(const Plugin&) = delete;

    const clap_param_info& parameter(const std::string& name) const
    {
        const auto found = std::find_if(parameters.begin(), parameters.end(), [&](const auto& p) { return name == p.name; });

        if (found == parameters.end())
            throw std::runtime_error("no parameter " + name);

        return *found;
    }

    clap_event_param_value event(const Change& change, int blockStart) const
    {
        const auto& info = parameter(change.parameter);

        if (change.value < info.min_value || change.value > info.max_value)
            throw std::runtime_error(change.parameter + " is out of range");

        clap_event_param_value e{};
        e.header = {sizeof(e), static_cast<std::uint32_t>(change.time - blockStart), CLAP_CORE_EVENT_SPACE_ID,
                    CLAP_EVENT_PARAM_VALUE, 0};
        e.param_id = info.id;
        e.cookie = info.cookie;
        e.note_id = e.port_index = -1;
        e.channel = e.key = -1;
        e.value = change.value;
        return e;
    }

    /** One block in place, with its events in order of time. */
    void process(float* left, float* right, int numSamples, const std::vector<clap_event_param_value>& events, bool playing)
    {
        clap_event_transport transport{};
        transport.header = {sizeof(transport), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_TRANSPORT, 0};
        transport.flags = playing ? CLAP_TRANSPORT_IS_PLAYING : 0u;

        std::array<float*, 2> channels{left, right};
        clap_audio_buffer buffer{};
        buffer.data32 = channels.data();
        buffer.channel_count = 2;
        clap_audio_buffer out = buffer;

        const auto in = listOf(events);

        clap_process block{};
        block.steady_time = -1;
        block.frames_count = static_cast<std::uint32_t>(numSamples);
        block.transport = &transport;
        block.audio_inputs = &buffer;
        block.audio_outputs = &out;
        block.audio_inputs_count = block.audio_outputs_count = 1;
        block.in_events = &in;
        block.out_events = &nowhere;

        if (plugin->process(plugin, &block) == CLAP_PROCESS_ERROR)
            throw std::runtime_error("the plugin reports an error");
    }

private:
    static const std::vector<clap_event_param_value>& eventsOf(const clap_input_events* list)
    {
        return *static_cast<const std::vector<clap_event_param_value>*>(list->ctx);
    }

    static clap_input_events listOf(const std::vector<clap_event_param_value>& events)
    {
        clap_input_events in{};
        in.ctx = const_cast<std::vector<clap_event_param_value>*>(&events);
        in.size = [](const clap_input_events* list) { return static_cast<std::uint32_t>(eventsOf(list).size()); };
        in.get = [](const clap_input_events* list, std::uint32_t i) { return &eventsOf(list)[i].header; };
        return in;
    }

    clap_output_events nowhere{nullptr, [](const clap_output_events*, const clap_event_header*) { return true; }};
    clap_host host{};
    const clap_plugin* plugin = nullptr;
    std::vector<clap_param_info> parameters;
};

/** How a host cuts the time into blocks: every blockSize samples, and also at `cuts` (in order). */
struct Blocks
{
    int size = 512;
    std::vector<int> cuts{};
};

/** What the host does before the first samples. */
struct Start
{
    std::vector<Change> before{};                    ///< values sent before the plugin is activated
    std::optional<std::vector<Change>> emptyCall{}; ///< a processing call without samples, with these events
};

/** A fresh plugin's output for `input`. The changes must be in order of time. */
inline Audio render(Audio audio, const std::vector<Change>& changes, const Blocks& blocks, double sampleRate = 48000.0,
                    bool playing = true, const Start& before = {})
{
    Plugin plugin(sampleRate, blocks.size, before.before);

    if (before.emptyCall)
    {
        std::vector<clap_event_param_value> events;

        for (const auto& change : *before.emptyCall)
            events.push_back(plugin.event(change, 0));

        plugin.process(audio[0].data(), audio[1].data(), 0, events, playing);
    }

    const int length = static_cast<int>(audio[0].size());
    auto change = changes.begin();
    auto cut = blocks.cuts.begin();

    for (int start = 0, end = 0; start < length; start = end)
    {
        end = std::min(length, (start / blocks.size + 1) * blocks.size);

        while (cut != blocks.cuts.end() && *cut <= start)
            ++cut;

        if (cut != blocks.cuts.end())
            end = std::min(end, *cut);

        std::vector<clap_event_param_value> events;

        for (; change != changes.end() && change->time < end; ++change)
            events.push_back(plugin.event(*change, start));

        plugin.process(audio[0].data() + start, audio[1].data() + start, end - start, events, playing);
    }

    return audio;
}
} // namespace claphost
