#include "XrlContainer.h"
#include "../../../External/zlib/zlib.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>

namespace Xrl
{
namespace
{
    constexpr std::uint64_t HeaderSize = 48;
    constexpr std::uint32_t Version = 1, Codec = 1, MaxEntries = 1000000;
    constexpr std::size_t BufferSize = 128 * 1024;
    constexpr char Magic[8] = { 'X', 'R', 'L', 'C', '\r', '\n', '\x1a', '\n' };

    void Require(bool condition, const std::string& error)
    {
        if (!condition) throw std::runtime_error("XRL: " + error);
    }

    void Write(std::ostream& stream, std::uint64_t value, unsigned bytes)
    {
        for (unsigned i = 0; i < bytes; ++i) stream.put(char(value >> (8 * i)));
        Require(bool(stream), "write failed (check available disk space)");
    }

    std::uint64_t Read(std::istream& stream, unsigned bytes)
    {
        std::uint64_t value = 0;
        for (unsigned i = 0; i < bytes; ++i)
        {
            const int ch = stream.get();
            Require(ch != std::char_traits<char>::eof(), "truncated header or directory");
            value |= std::uint64_t(static_cast<unsigned char>(ch)) << (8 * i);
        }
        return value;
    }

    std::uint64_t Position(std::ostream& stream)
    {
        const auto pos = stream.tellp();
        Require(pos >= 0, "cannot determine output position");
        return std::uint64_t(pos);
    }

    std::string Fold(std::string name)
    {
        // Windows treats ASCII path characters case-insensitively.
        for (char& c : name) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        return name;
    }

    std::uint32_t DirectoryCrc(std::istream& source, std::uint64_t bytes)
    {
        std::array<unsigned char, BufferSize> buffer;
        auto checksum = std::uint32_t(crc32(0, Z_NULL, 0));
        while (bytes)
        {
            const auto count = std::size_t((std::min)(bytes, std::uint64_t(buffer.size())));
            source.read(reinterpret_cast<char*>(buffer.data()), count);
            Require(source.gcount() == std::streamsize(count), "truncated directory");
            checksum = std::uint32_t(crc32(checksum, buffer.data(), uInt(count)));
            bytes -= count;
        }
        return checksum;
    }

    struct ZStream
    {
        z_stream stream = {};
        bool compress;
        explicit ZStream(bool packing) : compress(packing)
        {
            Require((packing ? deflateInit(&stream, Z_BEST_COMPRESSION) : inflateInit(&stream)) == Z_OK,
                "cannot initialize DEFLATE");
        }
        ~ZStream() { if (compress) deflateEnd(&stream); else inflateEnd(&stream); }
    };

    Entry Compress(std::ifstream& source, std::ostream& output, const std::string& name)
    {
        Entry result;
        result.name = name;
        result.offset = Position(output);
        result.crc = std::uint32_t(crc32(0, Z_NULL, 0));
        ZStream codec(true);
        std::array<unsigned char, BufferSize> in, out;
        int status = Z_OK;
        do
        {
            source.read(reinterpret_cast<char*>(in.data()), in.size());
            const auto count = source.gcount();
            Require(!source.bad() && (source.eof() || !source.fail()), "source read failed: " + name);
            result.size += std::uint64_t(count);
            result.crc = std::uint32_t(crc32(result.crc, in.data(), uInt(count)));
            codec.stream.next_in = in.data();
            codec.stream.avail_in = uInt(count);
            const int flush = source.eof() ? Z_FINISH : Z_NO_FLUSH;
            do
            {
                codec.stream.next_out = out.data();
                codec.stream.avail_out = uInt(out.size());
                status = deflate(&codec.stream, flush);
                Require(status == Z_OK || status == Z_STREAM_END, "compression failed: " + name);
                output.write(reinterpret_cast<const char*>(out.data()), out.size() - codec.stream.avail_out);
                Require(bool(output), "write failed: " + name);
            }
            while (codec.stream.avail_out == 0);
        }
        while (status != Z_STREAM_END);
        result.storedSize = Position(output) - result.offset;
        return result;
    }

    std::vector<Entry> Directory(std::ifstream& source)
    {
        source.seekg(0, std::ios::end);
        const auto end = source.tellg();
        Require(end >= std::streamoff(HeaderSize), "file is too small");
        const auto length = std::uint64_t(end);
        source.seekg(0);
        char magic[8];
        source.read(magic, sizeof(magic));
        Require(std::equal(std::begin(magic), std::end(magic), std::begin(Magic)), "invalid signature");
        Require(Read(source, 4) == Version, "unsupported container version");
        Require(Read(source, 4) == Codec, "unsupported compression method");
        const auto offset = Read(source, 8), bytes = Read(source, 8), count = Read(source, 8);
        const auto directoryChecksum = Read(source, 4);
        Require(Read(source, 4) == 0, "unsupported header flags");
        Require(offset >= HeaderSize && offset <= length && bytes == length - offset,
            "invalid directory bounds");
        Require(count > 0 && count <= MaxEntries && count <= bytes / 33, "invalid entry count");
        source.seekg(std::streamoff(offset));
        Require(DirectoryCrc(source, bytes) == directoryChecksum, "directory checksum mismatch");
        source.seekg(std::streamoff(offset));
        std::set<std::string> names;
        std::map<std::uint64_t, Entry> extents;
        std::vector<Entry> result;
        result.reserve(std::size_t(count));
        std::uint64_t remaining = bytes;
        for (std::uint64_t i = 0; i < count; ++i)
        {
            Require(remaining >= 33, "truncated directory");
            const auto nameBytes = Read(source, 4);
            Entry entry;
            entry.crc = std::uint32_t(Read(source, 4));
            entry.offset = Read(source, 8);
            entry.storedSize = Read(source, 8);
            entry.size = Read(source, 8);
            remaining -= 32;
            Require(nameBytes > 0 && nameBytes <= 4096 && nameBytes <= remaining, "invalid entry name length");
            entry.name.resize(std::size_t(nameBytes));
            source.read(&entry.name[0], std::streamsize(nameBytes));
            remaining -= nameBytes;
            Require(bool(source) && ValidName(entry.name), "unsafe entry path");
            Require(names.insert(Fold(entry.name)).second, "duplicate entry: " + entry.name);
            Require(entry.offset >= HeaderSize && entry.offset < offset && entry.storedSize > 0 &&
                entry.storedSize <= offset - entry.offset, "invalid payload bounds: " + entry.name);
            auto inserted = extents.emplace(entry.offset, entry);
            if (!inserted.second)
            {
                const auto& previous = inserted.first->second;
                Require(previous.storedSize == entry.storedSize && previous.size == entry.size &&
                    previous.crc == entry.crc, "inconsistent shared payload");
            }
            result.push_back(std::move(entry));
        }
        Require(remaining == 0, "unexpected directory data");
        std::uint64_t previousEnd = HeaderSize;
        for (const auto& extent : extents)
        {
            Require(extent.first == previousEnd, "overlapping or unindexed payload");
            previousEnd += extent.second.storedSize;
        }
        Require(previousEnd == offset, "unindexed payload data");
        for (const auto& name : names)
        {
            for (auto slash = name.find('/'); slash != std::string::npos; slash = name.find('/', slash + 1))
                Require(names.count(name.substr(0, slash)) == 0, "file/directory path collision");
        }
        return result;
    }

    void Decompress(std::ifstream& source, const Entry& entry, const std::filesystem::path& file)
    {
        Require(!std::filesystem::exists(file), "extracted paths collide on this filesystem: " + entry.name);
        std::ofstream output(file, std::ios::binary | std::ios::trunc);
        Require(bool(output), "cannot create extracted file: " + entry.name);
        source.clear();
        source.seekg(std::streamoff(entry.offset));
        ZStream codec(false);
        std::array<unsigned char, BufferSize> in, out;
        std::uint64_t remaining = entry.storedSize, produced = 0;
        std::uint32_t checksum = std::uint32_t(crc32(0, Z_NULL, 0));
        int status = Z_OK;
        while (status != Z_STREAM_END)
        {
            if (codec.stream.avail_in == 0 && remaining)
            {
                const auto count = std::size_t((std::min)(remaining, std::uint64_t(in.size())));
                source.read(reinterpret_cast<char*>(in.data()), count);
                Require(source.gcount() == std::streamsize(count), "truncated payload: " + entry.name);
                remaining -= count;
                codec.stream.next_in = in.data();
                codec.stream.avail_in = uInt(count);
            }
            const auto available = codec.stream.avail_in;
            codec.stream.next_out = out.data();
            codec.stream.avail_out = uInt(out.size());
            status = inflate(&codec.stream, Z_NO_FLUSH);
            Require(status == Z_OK || status == Z_STREAM_END, "damaged DEFLATE data: " + entry.name);
            const auto count = out.size() - codec.stream.avail_out;
            Require(produced <= entry.size && count <= entry.size - produced,
                "expanded data exceeds declared size: " + entry.name);
            Require(count || codec.stream.avail_in < available || status == Z_STREAM_END,
                "incomplete DEFLATE stream: " + entry.name);
            produced += count;
            checksum = std::uint32_t(crc32(checksum, out.data(), uInt(count)));
            output.write(reinterpret_cast<const char*>(out.data()), count);
            Require(bool(output), "extraction write failed: " + entry.name);
        }
        output.close();
        Require(bool(output), "extraction close failed: " + entry.name);
        Require(remaining == 0 && codec.stream.avail_in == 0 && produced == entry.size && checksum == entry.crc,
            "payload size/checksum mismatch: " + entry.name);
    }
}

bool ValidName(const std::string& name)
{
    if (name.empty() || name.size() > 4096 || name.front() == '/' || name.back() == '/') return false;
    for (unsigned char ch : name)
        if (ch < 32 || ch == 127 || ch == '\\' || ch == ':' || ch == '*' || ch == '?' ||
            ch == '"' || ch == '<' || ch == '>' || ch == '|') return false;
    // Validate UTF-8 rather than letting Windows normalize malformed paths.
    for (std::size_t i = 0; i < name.size();)
    {
        const auto ch = static_cast<unsigned char>(name[i++]);
        if (ch < 128) continue;
        unsigned more = ch >= 0xc2 && ch <= 0xdf ? 1 : ch >= 0xe0 && ch <= 0xef ? 2 :
            ch >= 0xf0 && ch <= 0xf4 ? 3 : 99;
        if (more == 99 || more > name.size() - i) return false;
        const auto first = static_cast<unsigned char>(name[i]);
        if ((ch == 0xe0 && first < 0xa0) || (ch == 0xed && first >= 0xa0) ||
            (ch == 0xf0 && first < 0x90) || (ch == 0xf4 && first >= 0x90)) return false;
        while (more--) if ((static_cast<unsigned char>(name[i++]) & 0xc0) != 0x80) return false;
    }
    std::size_t begin = 0;
    while (begin < name.size())
    {
        const auto slash = name.find('/', begin);
        const auto segment = name.substr(begin, slash == std::string::npos ? slash : slash - begin);
        if (segment.empty() || segment.back() == '.' || segment.back() == ' ') return false;
        const auto stem = Fold(segment.substr(0, segment.find('.')));
        if (stem == "con" || stem == "prn" || stem == "aux" || stem == "nul" || stem == "conin$" ||
            stem == "conout$" || (stem.size() == 4 && (stem.substr(0, 3) == "com" || stem.substr(0, 3) == "lpt") &&
                stem[3] >= '0' && stem[3] <= '9')) return false;
        if (slash == std::string::npos) break;
        begin = slash + 1;
    }
    return true;
}

void Pack(const std::filesystem::path& output, const std::vector<Input>& files, const Progress& progress)
{
    Require(!files.empty() && files.size() <= MaxEntries, "invalid input count");
    Require(!std::filesystem::exists(output), "staging file already exists");
    std::set<std::string> names;
    for (const auto& input : files)
    {
        Require(ValidName(input.name) && names.insert(Fold(input.name)).second, "invalid/duplicate input path: " + input.name);
        Require(std::filesystem::is_regular_file(input.file) && !std::filesystem::is_symlink(input.file),
            "input is not a regular file: " + input.name);
    }
    for (const auto& name : names)
        for (auto slash = name.find('/'); slash != std::string::npos; slash = name.find('/', slash + 1))
            Require(names.count(name.substr(0, slash)) == 0, "file/directory input collision");
    std::ofstream stream(output, std::ios::binary | std::ios::trunc);
    Require(bool(stream), "cannot create archive");
    stream.write(Magic, sizeof(Magic));
    Write(stream, Version, 4);
    Write(stream, Codec, 4);
    for (int i = 0; i < 4; ++i) Write(stream, 0, 8);
    std::map<std::filesystem::path, Entry> shared;
    std::vector<Entry> entries;
    entries.reserve(files.size());
    for (const auto& input : files)
    {
        if (progress) progress(input.name, entries.size(), files.size());
        const auto path = std::filesystem::canonical(input.file);
        const auto found = shared.find(path);
        if (found != shared.end())
        {
            Entry entry = found->second;
            entry.name = input.name;
            entries.push_back(std::move(entry));
        }
        else
        {
            const auto beforeSize = std::filesystem::file_size(path);
            const auto beforeTime = std::filesystem::last_write_time(path);
            std::ifstream source(path, std::ios::binary);
            Require(bool(source), "cannot read input: " + input.name);
            Entry entry = Compress(source, stream, input.name);
            Require(entry.size == beforeSize && std::filesystem::file_size(path) == beforeSize &&
                std::filesystem::last_write_time(path) == beforeTime, "input changed during save: " + input.name);
            shared.emplace(path, entry);
            entries.push_back(std::move(entry));
        }
    }
    const auto offset = Position(stream);
    for (const auto& entry : entries)
    {
        Write(stream, entry.name.size(), 4);
        Write(stream, entry.crc, 4);
        Write(stream, entry.offset, 8);
        Write(stream, entry.storedSize, 8);
        Write(stream, entry.size, 8);
        stream.write(entry.name.data(), entry.name.size());
        Require(bool(stream), "directory write failed");
    }
    const auto bytes = Position(stream) - offset;
    stream.seekp(16);
    Write(stream, offset, 8);
    Write(stream, bytes, 8);
    Write(stream, entries.size(), 8);
    stream.close();
    Require(bool(stream), "cannot finish archive");
    std::ifstream directory(output, std::ios::binary);
    directory.seekg(std::streamoff(offset));
    const auto checksum = DirectoryCrc(directory, bytes);
    directory.close();
    std::fstream header(output, std::ios::binary | std::ios::in | std::ios::out);
    header.seekp(40);
    Write(header, checksum, 4);
    header.close();
    Require(bool(header), "cannot finish directory checksum");
}

std::vector<Entry> Inspect(const std::filesystem::path& archive)
{
    std::ifstream source(archive, std::ios::binary);
    Require(bool(source), "cannot open archive");
    return Directory(source);
}

void ExtractEntry(const std::filesystem::path& archive, const std::string& name, const std::filesystem::path& output)
{
    std::ifstream source(archive, std::ios::binary);
    Require(bool(source), "cannot open archive");
    const auto entries = Directory(source);
    const auto entry = std::find_if(entries.begin(), entries.end(), [&](const Entry& candidate) { return candidate.name == name; });
    Require(entry != entries.end(), "missing entry: " + name);
    Require(entry->size <= std::filesystem::space(output.parent_path()).available, "not enough disk space to extract entry");
    Decompress(source, *entry, output);
}

void Extract(const std::filesystem::path& archive, const std::filesystem::path& destination, const Progress& progress)
{
    Require(std::filesystem::is_directory(destination) && std::filesystem::is_empty(destination) &&
        !std::filesystem::is_symlink(destination), "extraction directory must be empty");
    std::ifstream source(archive, std::ios::binary);
    Require(bool(source), "cannot open archive");
    const auto entries = Directory(source);
    std::uint64_t total = 0;
    for (const auto& entry : entries)
    {
        Require(entry.size <= (std::numeric_limits<std::uint64_t>::max)() - total, "expanded size overflow");
        total += entry.size;
    }
    Require(total <= std::filesystem::space(destination).available, "not enough disk space to unpack resources");
    std::size_t index = 0;
    for (const auto& entry : entries)
    {
        if (progress) progress(entry.name, index++, entries.size());
        const auto path = destination / std::filesystem::u8path(entry.name);
        std::filesystem::create_directories(path.parent_path());
        Decompress(source, entry, path);
    }
}
}
