#include "../../../Editors/XrECore/stdafx.h"
#include "../../../Editors/XrECore/Editor/ImageManager.h"
#include "../../../Editors/LevelEditor/Builder/LODAtlas.h"
#include "../../../Editors/XrDXT/CompressionProgress.h"
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <vector>

extern "C" __declspec(dllimport) int DXTCompress(const char*, u8*, u8*, u32, u32, u32, STextureParams*, u32);

static void Require(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}

struct ProgressProbe
{
    float last = 0;
    unsigned calls = 0, intermediate = 0;
    bool monotonic = true;
    static void Report(float fraction, void* context)
    {
        auto& probe = *static_cast<ProgressProbe*>(context);
        probe.monotonic = probe.monotonic && fraction >= probe.last && fraction >= 0 && fraction <= 1;
        probe.last = fraction;
        ++probe.calls;
        if (fraction > 0 && fraction < 1) ++probe.intermediate;
    }
};

static std::vector<char> Read(const char* path)
{
    std::ifstream file(path, std::ios::binary);
    Require(bool(file), "DDS output missing");
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

static double ErrorDXT5(const std::vector<char>& bytes, const std::vector<u32>& pixels, unsigned width, unsigned height)
{
    Require(bytes.size() == 128 + width*height && std::string(bytes.data(), 4) == "DDS ", "invalid DXT5 file layout");
    double squared = 0;
    for (unsigned by = 0; by < height/4; ++by)
        for (unsigned bx = 0; bx < width/4; ++bx)
        {
            const auto* block = (const u8*)bytes.data() + 128 + (by*(width/4)+bx)*16;
            unsigned alpha[8] = {block[0], block[1]};
            if (alpha[0] > alpha[1])
                for (unsigned i = 2; i < 8; ++i) alpha[i] = ((8-i)*alpha[0] + (i-1)*alpha[1])/7;
            else
            {
                for (unsigned i = 2; i < 6; ++i) alpha[i] = ((6-i)*alpha[0] + (i-1)*alpha[1])/5;
                alpha[6] = 0; alpha[7] = 255;
            }
            unsigned color[4][3];
            for (unsigned i = 0; i < 2; ++i)
            {
                const unsigned value = block[8+i*2] | (block[9+i*2] << 8);
                color[i][0] = ((value >> 11) << 3) | ((value >> 11) >> 2);
                color[i][1] = (((value >> 5)&63) << 2) | (((value >> 5)&63) >> 4);
                color[i][2] = ((value&31) << 3) | ((value&31) >> 2);
            }
            for (unsigned c = 0; c < 3; ++c)
            {
                color[2][c] = (2*color[0][c]+color[1][c])/3;
                color[3][c] = (color[0][c]+2*color[1][c])/3;
            }
            u64 alphaBits = 0;
            for (unsigned i = 0; i < 6; ++i) alphaBits |= u64(block[2+i]) << (8*i);
            u32 colorBits = 0;
            for (unsigned i = 0; i < 4; ++i) colorBits |= u32(block[12+i]) << (8*i);
            for (unsigned i = 0; i < 16; ++i)
            {
                const u32 source = pixels[(by*4+i/4)*width + bx*4+i%4];
                for (unsigned channel = 0; channel < 4; ++channel)
                {
                    const unsigned decoded = channel == 3 ? alpha[(alphaBits >> (i*3))&7] : color[(colorBits >> (i*2))&3][channel];
                    const unsigned shift[] = {16, 8, 0, 24}; // engine pixels are BGRA, decoder is RGBA
                    const double delta = double(decoded) - ((source >> shift[channel])&255);
                    squared += delta*delta;
                }
            }
        }
    return squared / (pixels.size()*4);
}

int main()
{
    Memory._initialize();
    try
    {
        for (unsigned count : {1u, 2u, 8u, 9u, 100u, 512u})
        {
            LODAtlas::Layout layout;
            Require(LODAtlas::Fit(count, layout), "valid LOD count rejected");
            Require(layout.width <= 4096 && layout.height <= 4096, "atlas too large");
            std::vector<bool> occupied(layout.Capacity());
            for (unsigned tile = 0; tile < count; ++tile)
            {
                const auto cell = layout.Y(tile) / 64 * layout.Columns() + layout.X(tile) / 512;
                Require(cell < occupied.size() && !occupied[cell], "overlapping atlas tiles");
                occupied[cell] = true;
                float u = 0, v = 0;
                LODAtlas::RemapUV(u, v, tile, layout);
                Require(u == float(layout.X(tile))/layout.width && v == float(layout.Y(tile))/layout.height,
                    "tile UV origin changed");
                u = 1; v = 1;
                LODAtlas::RemapUV(u, v, tile, layout);
                Require(u <= 1 && v <= 1, "tile UVs outside atlas");
            }
        }
        LODAtlas::Layout layout;
        Require(!LODAtlas::Fit(0, layout) && !LODAtlas::Fit(513, layout), "invalid atlas size accepted");
        Require(LODAtlas::Fit(9, layout), "atlas layout failed");
        std::vector<u32> atlas(layout.width * layout.height, 0), tile(512*64);
        for (unsigned i = 0; i < tile.size(); ++i) tile[i] = i + 1;
        unsigned rows = 0;
        LODAtlas::CopyTile(atlas.data(), tile.data(), layout, 8, [&]() { ++rows; });
        Require(rows == 64, "copy progress omitted rows");
        for (unsigned y = 0; y < 64; ++y)
            for (unsigned x = 0; x < 512; ++x)
                Require(atlas[(layout.Y(8)+y)*layout.width + layout.X(8)+x] == tile[y*512+x],
                    "color/normal tile was rotated or corrupted");
        Require(atlas[0] == 0, "copy touched another tile");

        STextureParams options;
        options.width = 512;
        options.height = 256;
        options.fmt = STextureParams::tfDXT5;
        options.type = STextureParams::ttImage;
        options.flags.assign(STextureParams::flDitherColor);
        options.mip_filter = STextureParams::kMIPFilterAdvanced;
        std::vector<u32> pixels(options.width * options.height);
        for (unsigned y = 0; y < options.height; ++y)
            for (unsigned x = 0; x < options.width; ++x)
                pixels[y*options.width+x] = color_rgba(x%256, y%256, (x+y)%256, (x*3+y)%256);
        char directory[MAX_PATH], ordinary[MAX_PATH], tracked[MAX_PATH];
        GetTempPathA(MAX_PATH, directory);
        xr_sprintf(ordinary, "%slod-plain-%lu.dds", directory, GetCurrentProcessId());
        xr_sprintf(tracked, "%slod-tracked-%lu.dds", directory, GetCurrentProcessId());
        Require(DXTCompress(ordinary, (u8*)pixels.data(), nullptr, options.width, options.height,
            options.width*4, &options, 4) == 1, "ordinary DDS compression failed");
        ProgressProbe probe;
        Require(DXTCompressWithProgress(tracked, (u8*)pixels.data(), nullptr, options.width, options.height,
            options.width*4, &options, 4, ProgressProbe::Report, &probe) == 1, "tracked DDS compression failed");
        const double baselineError = ErrorDXT5(Read(ordinary), pixels, options.width, options.height);
        const double trackedError = ErrorDXT5(Read(tracked), pixels, options.width, options.height);
        // Dithered NVTT output need not be byte-identical. Compare decoded
        // pixels against the same source instead of requiring one encoding.
        Require(trackedError <= baselineError*1.03 + 0.1, "tracked compression reduced image quality");
        DeleteFileA(ordinary);
        DeleteFileA(tracked);
        Require(probe.monotonic && probe.last == 1 && probe.intermediate > 0, "compression progress does not advance");
        std::cout << "PASS: atlas boundaries/overlaps, tile pixels, UVs, DXT5 decoded MSE "
            << baselineError << " -> " << trackedError << ", " << probe.intermediate << " intermediate compression updates\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
