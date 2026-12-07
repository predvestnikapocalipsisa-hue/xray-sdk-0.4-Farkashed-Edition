#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

// Independent of the editor's 32-bit IReader/IWriter and memory allocator.
namespace Xrl
{
    struct Input
    {
        std::string name; // UTF-8, relative, forward slashes
        std::filesystem::path file;
    };

    struct Entry
    {
        std::string name;
        std::uint64_t offset = 0, storedSize = 0, size = 0;
        std::uint32_t crc = 0;
    };

    using Progress = std::function<void(const std::string&, std::size_t, std::size_t)>;

    // Pack writes a new staging file. Publication/replacement belongs to the caller.
    void Pack(const std::filesystem::path& output, const std::vector<Input>& files,
        const Progress& progress = {});
    std::vector<Entry> Inspect(const std::filesystem::path& archive);
    void ExtractEntry(const std::filesystem::path& archive, const std::string& name,
        const std::filesystem::path& output);
    // The destination must be a newly created, empty directory owned by the caller.
    void Extract(const std::filesystem::path& archive, const std::filesystem::path& destination,
        const Progress& progress = {});
    bool ValidName(const std::string& name);
}
