// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

// Two-dimensional little-endian float32 .npy files in C order: a read-only view, and a writer.

#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <stdexcept>
#include <string>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

class Npy
{
public:
    explicit Npy(const std::string& path)
    {
        const int file = ::open(path.c_str(), O_RDONLY);

        if (file < 0)
            throw std::runtime_error("cannot open " + path);

        struct stat info{};
        ::fstat(file, &info);
        bytes = static_cast<std::size_t>(info.st_size);
        mapping = ::mmap(nullptr, bytes, PROT_READ, MAP_PRIVATE, file, 0);
        ::close(file);

        if (mapping == MAP_FAILED)
            throw std::runtime_error("cannot map " + path);

        const char* start = static_cast<const char*>(mapping);

        if (bytes < 12 || std::memcmp(start, "\x93NUMPY\x01", 7) != 0)
            throw std::runtime_error(path + ": not a version 1 .npy file");

        std::uint16_t headerBytes = 0;
        std::memcpy(&headerBytes, start + 8, 2);
        const std::string header(start + 10, headerBytes);

        if (header.find("'<f4'") == std::string::npos ||
            header.find("'fortran_order': False") == std::string::npos)
            throw std::runtime_error(path + ": expected float32 in C order");

        const auto open = header.find('(', header.find("'shape'"));
        std::size_t used = 0;
        rows = std::stoul(header.substr(open + 1), &used);
        columns = std::stoul(header.substr(header.find(',', open) + 1));
        data = reinterpret_cast<const float*>(start + 10 + headerBytes);

        if (10 + headerBytes + rows * columns * sizeof(float) > bytes)
            throw std::runtime_error(path + ": shorter than its header says");
    }

    ~Npy() { ::munmap(mapping, bytes); }
    Npy(const Npy&) = delete;
    Npy& operator=(const Npy&) = delete;

    const float* row(std::size_t index) const { return data + index * columns; }

    std::size_t rows = 0, columns = 0;

private:
    void* mapping = nullptr;
    std::size_t bytes = 0;
    const float* data = nullptr;
};

inline void writeNpy(const std::string& path, const std::vector<std::vector<float>>& rows)
{
    std::string header = "{'descr': '<f4', 'fortran_order': False, 'shape': (" + std::to_string(rows.size()) +
                         ", " + std::to_string(rows[0].size()) + "), }";
    header.resize((10 + header.size() + 64) / 64 * 64 - 10, ' ');
    header.back() = '\n';
    std::ofstream file(path, std::ios::binary);
    const auto size = static_cast<std::uint16_t>(header.size());
    file.write("\x93NUMPY\x01\x00", 8);
    file.write(reinterpret_cast<const char*>(&size), 2);
    file << header;

    for (const auto& r : rows)
        file.write(reinterpret_cast<const char*>(r.data()), static_cast<std::streamsize>(r.size() * 4));

    if (!file)
        throw std::runtime_error("cannot write " + path);
}
