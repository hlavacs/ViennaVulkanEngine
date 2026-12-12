/** @file @brief Offline asset baker: unique grass, sand and snow maps for the entire 2400-metre ground plane.
 * Run racer_bake_ground <assets/racer/textures>. The game loads the committed JPGs; it never runs this tool.
 */
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace {
constexpr int size=4096; ///< A single map covers the whole plane, rather than a small repeated tile.
constexpr float metres=2400.F; ///< Must match the ground.obj square.

/// @brief Stable lattice value; unsigned arithmetic deliberately wraps, independently of platform.
float randomAt(int x,int y,std::uint32_t seed) {
    std::uint32_t value=static_cast<std::uint32_t>(x)*0x9e3779b9U+static_cast<std::uint32_t>(y)*0x85ebca6bU+seed;
    value^=value>>16U; value*=0x7feb352dU; value^=value>>15U; value*=0x846ca68bU; value^=value>>16U;
    return static_cast<float>(value>>8U)/16777215.F;
}

/// @brief Smooth, nonperiodic value noise; no modulo operation wraps a small source image across the landscape.
float noise(float x,float y,std::uint32_t seed) {
    const int ix=static_cast<int>(std::floor(x)), iy=static_cast<int>(std::floor(y));
    const auto smooth=[](float f) { return f*f*f*(f*(f*6.F-15.F)+10.F); };
    const float u=smooth(x-ix), v=smooth(y-iy);
    return std::lerp(std::lerp(randomAt(ix,iy,seed),randomAt(ix+1,iy,seed),u),
        std::lerp(randomAt(ix,iy+1,seed),randomAt(ix+1,iy+1,seed),u),v);
}

/// @brief Broad natural patches with smaller irregular edges; rotated samples avoid a visible axis-aligned lattice.
float patches(float x,float z,float scale,std::uint32_t seed) {
    float value{},weight=.55F;
    for (int octave{}; octave<4; ++octave) {
        value+=weight*noise(x/scale,z/scale,seed+octave*91U);
        const float next=.8F*x+.6F*z;
        z=-.6F*x+.8F*z; x=next; scale*=.47F; weight*=.5F;
    }
    return value/1.03125F;
}

/// @brief Writes a continuous colour field: meadow patches, softly wind-shaped sand, or low-contrast snow drifts.
bool bake(const std::filesystem::path &folder,int kind) {
    constexpr std::array names{"terrain_grass.jpg","terrain_sand.jpg","terrain_snow.jpg"};
    constexpr std::array<std::array<float,3>,3> low{{{65,85,36},{157,126,82},{206,220,232}}};
    constexpr std::array<std::array<float,3>,3> high{{{133,139,72},{208,179,128},{242,244,246}}};
    std::vector<unsigned char> pixels(static_cast<std::size_t>(size)*size*3);
    for (int y{}; y<size; ++y) {
        for (int x{}; x<size; ++x) {
            const float wx=(static_cast<float>(x)+.5F)*metres/size-metres*.5F;
            const float wz=(static_cast<float>(y)+.5F)*metres/size-metres*.5F;
            // Warped broad patches carry the appearance; fine noise is restrained so distance filtering stays calm.
            const float warp=24.F*(noise(wx/95.F,wz/95.F,29U)-.5F);
            const float broad=patches(wx+warp,wz-warp,kind==0 ? 85.F : 140.F,610U+kind*151U);
            const float detail=noise(wx/2.3F,wz/2.3F,991U+kind*17U)-.5F;
            const float grain=randomAt(x,y,731U+kind*43U)-.5F;
            const float wind=kind==1 ? noise((wx+.43F*wz+warp)/5.F,wz/65.F,412U)-.5F : 0.F;
            const float mix=std::clamp(.5F+(broad-.5F)*1.8F,0.F,1.F);
            const float fine=kind==0 ? 10.F*detail+5.F*grain : kind==1 ? 4.F*detail+2.F*grain+3.F*wind : 2.F*detail+grain;
            for (std::size_t channel{}; channel<3; ++channel) {
                const float value=std::lerp(low[kind][channel],high[kind][channel],mix)+fine;
                pixels[(static_cast<std::size_t>(y)*size+x)*3+channel]=static_cast<unsigned char>(std::clamp(value,0.F,255.F));
            }
        }
    }
    const auto path=(folder/names[kind]).string();
    const bool saved=stbi_write_jpg(path.c_str(),size,size,3,pixels.data(),92)!=0;
    std::cout << path << " " << size << 'x' << size << " unique_world_metres=" << metres << " saved=" << saved << '\n';
    return saved;
}
} // namespace

/// @brief Regenerates checked-in assets; an explicit output directory keeps accidental writes out of arbitrary folders.
int main(int argc,char **argv) {
    if (argc!=2) { std::cerr << "Usage: racer_bake_ground <assets/racer/textures>\n"; return 1; }
    const std::filesystem::path folder{argv[1]};
    std::filesystem::create_directories(folder);
    for (int kind{}; kind<3; ++kind) { if (!bake(folder,kind)) { return 2; } }
    return 0;
}
