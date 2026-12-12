/** @file @brief Facade captures checking front/back visibility for imported and generated geometry. */
import std;
import VVEngine;

namespace {
constexpr std::uint32_t imageSide{96}; ///< Small deterministic scene-only readback.

/// @brief A sea origin above its actual surface changes origin-sort order as the camera rises past six metres.
std::filesystem::path seaOrderFixture(const std::filesystem::path &directory, bool partialCastle) {
    const auto name=partialCastle ? "sea-order-partial" : "sea-order-opaque";
    std::ofstream binary(directory / (std::string{name}+".bin"),std::ios::binary);
    const std::array<float,12> normals{0,1,0, 0,1,0, 0,1,0, 0,1,0};
    const std::array<std::uint32_t,6> indices{0,1,2,0,2,3};
    for (const bool sea : {false,true}) {
        const float radius=sea ? 30.F : 3.F, y=sea ? -10.F : 0.F;
        const std::array<float,12> positions{-radius,y,-radius, -radius,y,radius, radius,y,radius, radius,y,-radius};
        binary.write(reinterpret_cast<const char *>(positions.data()),sizeof(positions));
        binary.write(reinterpret_cast<const char *>(normals.data()),sizeof(normals));
        binary.write(reinterpret_cast<const char *>(indices.data()),sizeof(indices));
    }
    const auto path=directory / (std::string{name}+".gltf");
    std::ofstream scene(path);
    scene << R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0,1]}],)"
        << R"("nodes":[{"mesh":0,"translation":[0,2,0]},{"mesh":1,"translation":[0,10,0]}],)"
        << R"("buffers":[{"uri":")" << name << R"(.bin","byteLength":240}],"bufferViews":[)"
        << R"({"buffer":0,"byteOffset":0,"byteLength":48},{"buffer":0,"byteOffset":48,"byteLength":48},{"buffer":0,"byteOffset":96,"byteLength":24},)"
        << R"({"buffer":0,"byteOffset":120,"byteLength":48},{"buffer":0,"byteOffset":168,"byteLength":48},{"buffer":0,"byteOffset":216,"byteLength":24}],)"
        << R"("accessors":[{"bufferView":0,"componentType":5126,"count":4,"type":"VEC3","min":[-3,0,-3],"max":[3,0,3]},)"
        << R"({"bufferView":1,"componentType":5126,"count":4,"type":"VEC3"},{"bufferView":2,"componentType":5125,"count":6,"type":"SCALAR"},)"
        << R"({"bufferView":3,"componentType":5126,"count":4,"type":"VEC3","min":[-30,-10,-30],"max":[30,-10,30]},)"
        << R"({"bufferView":4,"componentType":5126,"count":4,"type":"VEC3"},{"bufferView":5,"componentType":5125,"count":6,"type":"SCALAR"}],)"
        << R"("materials":[{"name":"castle","alphaMode":"BLEND","doubleSided":false,"pbrMetallicRoughness":{"baseColorFactor":[1,0.6,0,)"
        << (partialCastle ? .5F : 1.F) << R"(],"metallicFactor":0}},)"
        << R"({"name":"sea","alphaMode":"BLEND","doubleSided":true,"pbrMetallicRoughness":{"baseColorFactor":[0,0,1,0.5],"metallicFactor":0}}],)"
        << R"("meshes":[{"primitives":[{"attributes":{"POSITION":0,"NORMAL":1},"indices":2,"material":0}]},)"
        << R"({"primitives":[{"attributes":{"POSITION":3,"NORMAL":4},"indices":5,"material":1}]}]})";
    if (!binary || !scene) { throw std::runtime_error("Unable to write the sea-order fixture"); }
    return path;
}

/// @brief Checks occlusion while object-origin sorting changes, including a partial-alpha control with known blending.
bool checkSeaOrder(vve::Engine<> &engine, vve::RenderSystem &render, vve::AssetSystem &assets,
    vve::WindowHandle window, const std::filesystem::path &directory, std::string_view name, vve::Vec3 eye, bool partialCastle) {
    using namespace vve;
    render.clearScene(); render.setBackgroundColor(LinearColor{.value={0,0,0}});
    const auto scene=assets.loadScene(seaOrderFixture(directory,partialCastle));
    if (!scene) { return false; }
    const auto instance=render.instantiateScene(*scene);
    const auto objects=instance ? render.sceneInstanceObjects(*instance) : std::expected<Vector<RenderObjectHandle>,Error>{std::unexpected(Error::missing_object)};
    if (!objects || objects->size()!=2) { return false; }
    for (const auto object : *objects) { if (!render.setObjectUnlit(object,true)) { return false; } }
    render.setCamera(Camera::lookAt(Position{.value=eye},Position{.value={0,2,0}}));
    if (!engine.step()) { return false; }
    const auto pixels=render.captureFrameLinear(window);
    if (!pixels || pixels->size()!=imageSide*imageSide) { return false; }
    Vec3 mean{};
    for (std::uint32_t y=imageSide/2-3;y<imageSide/2+3;++y) {
        for (std::uint32_t x=imageSide/2-3;x<imageSide/2+3;++x) {
            const auto &pixel=(*pixels)[y*imageSide+x];
            mean.x+=pixel.x/36.F; mean.y+=pixel.y/36.F; mean.z+=pixel.z/36.F;
        }
    }
    const Vec3 expected=partialCastle ? Vec3{.5F,.3F,.25F} : Vec3{1,.6F,0};
    const auto sea=(*pixels)[(imageSide/2)*imageSide+8];
    const bool correct=std::abs(mean.x-expected.x)<.03F && std::abs(mean.y-expected.y)<.03F
        && std::abs(mean.z-expected.z)<.03F && sea.x<.03F && sea.y<.03F && std::abs(sea.z-.5F)<.03F;
    const float castleDistance=eye.x*eye.x+(eye.y-2)*(eye.y-2)+eye.z*eye.z;
    const float seaDistance=eye.x*eye.x+(eye.y-10)*(eye.y-10)+eye.z*eye.z;
    std::println("[WebGpuCullingTests] case={} eye_y={} castle_origin_distance2={} sea_origin_distance2={} sea_sorted_first={} centre={},{},{} expected={},{},{} sea_blue={} passed={}",
        name,eye.y,castleDistance,seaDistance,seaDistance>castleDistance,mean.x,mean.y,mean.z,expected.x,expected.y,expected.z,sea.z,correct);
    if (!render.captureFrameToPng(directory/(std::string{name}+".png"))) { return false; }
    return correct;
}

/// @brief Writes one blended mesh with an opaque red front triangle followed by an opaque green rear triangle.
std::filesystem::path overlappingFixture(const std::filesystem::path &directory) {
    const std::array<float,48> attributes{
        -1,-1,.25F, 1,-1,.25F, 0,1,.25F, -1,-1,-.25F, 1,-1,-.25F, 0,1,-.25F,
        0,0,1, 0,0,1, 0,0,1, 0,0,1, 0,0,1, 0,0,1,
        .25F,.5F, .25F,.5F, .25F,.5F, .75F,.5F, .75F,.5F, .75F,.5F};
    const std::array<std::uint32_t,6> indices{0,1,2,3,4,5};
    std::ofstream binary(directory / "overlap.bin",std::ios::binary);
    binary.write(reinterpret_cast<const char *>(attributes.data()),sizeof(attributes));
    binary.write(reinterpret_cast<const char *>(indices.data()),sizeof(indices));
    std::ofstream texture(directory / "overlap.ppm",std::ios::binary);
    texture << "P6\n2 1\n255\n";
    const std::array<unsigned char,6> colours{255,0,0,0,255,0};
    texture.write(reinterpret_cast<const char *>(colours.data()),colours.size());
    const auto path=directory / "overlap.gltf";
    std::ofstream scene(path);
    scene << R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0}],)"
        << R"("buffers":[{"uri":"overlap.bin","byteLength":216}],"bufferViews":[)"
        << R"({"buffer":0,"byteOffset":0,"byteLength":72},{"buffer":0,"byteOffset":72,"byteLength":72},)"
        << R"({"buffer":0,"byteOffset":144,"byteLength":48},{"buffer":0,"byteOffset":192,"byteLength":24}],)"
        << R"("accessors":[{"bufferView":0,"componentType":5126,"count":6,"type":"VEC3","min":[-1,-1,-0.25],"max":[1,1,0.25]},)"
        << R"({"bufferView":1,"componentType":5126,"count":6,"type":"VEC3"},{"bufferView":2,"componentType":5126,"count":6,"type":"VEC2"},)"
        << R"({"bufferView":3,"componentType":5125,"count":6,"type":"SCALAR"}],"images":[{"uri":"overlap.ppm"}],"textures":[{"source":0}],)"
        << R"("materials":[{"alphaMode":"BLEND","doubleSided":false,"pbrMetallicRoughness":{"baseColorTexture":{"index":0},"metallicFactor":0}}],)"
        << R"("meshes":[{"primitives":[{"attributes":{"POSITION":0,"NORMAL":1,"TEXCOORD_0":2},"indices":3,"material":0}]}]})";
    if (!binary || !texture || !scene) { throw std::runtime_error("Unable to write the overlapping blended-mesh fixture"); }
    return path;
}

/// @brief Writes one known CCW glTF triangle whose material and node handedness vary independently.
std::filesystem::path triangleFixture(const std::filesystem::path &directory, bool doubleSided,
    std::string_view alphaMode, bool mirrored) {
    const auto name = std::format("{}-{}-{}", doubleSided, alphaMode, mirrored);
    const auto binary = directory / (name + ".bin");
    const std::array<float, 18> vertices{-1,-1,0, 1,-1,0, 0,1,0, 0,0,1, 0,0,1, 0,0,1};
    const std::array<std::uint32_t, 3> indices{0,1,2};
    std::ofstream data(binary, std::ios::binary);
    data.write(reinterpret_cast<const char *>(vertices.data()), sizeof(vertices));
    data.write(reinterpret_cast<const char *>(indices.data()), sizeof(indices));
    data.close();
    const auto path = directory / (name + ".gltf");
    std::ofstream scene(path);
    const auto alpha = alphaMode == "BLEND" ? 0.5F : 1.0F;
    const auto gltfAlpha = alphaMode == "BLEND_OPAQUE" ? std::string_view{"BLEND"} : alphaMode;
    scene << R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0,"scale":[)"
        << (mirrored ? -1 : 1) << R"(,1,1]}],"buffers":[{"uri":")" << binary.filename().string()
        << R"(","byteLength":84}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36,"target":34962},)"
        << R"({"buffer":0,"byteOffset":36,"byteLength":36,"target":34962},{"buffer":0,"byteOffset":72,"byteLength":12,"target":34963}],)"
        << R"("accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","min":[-1,-1,0],"max":[1,1,0]},)"
        << R"({"bufferView":1,"componentType":5126,"count":3,"type":"VEC3"},{"bufferView":2,"componentType":5125,"count":3,"type":"SCALAR"}],)"
        << R"("materials":[{"doubleSided":)" << (doubleSided ? "true" : "false")
        << R"(,"alphaMode":")" << gltfAlpha << R"(","pbrMetallicRoughness":{"baseColorFactor":[1,0.6,0,)"
        << alpha << R"(],"metallicFactor":0,"roughnessFactor":1}}],)"
        << R"("meshes":[{"primitives":[{"attributes":{"POSITION":0,"NORMAL":1},"indices":2,"material":0}]}]})";
    if (!data || !scene) { throw std::runtime_error("Unable to write the glTF culling fixture"); }
    return path;
}

/// @brief Captures the centre patch in linear HDR so lighting/PNG encoding cannot hide a missing triangle.
bool checkVisibility(vve::Engine<> &engine, vve::RenderSystem &render, vve::WindowHandle window,
    const std::filesystem::path &directory, std::string_view name, vve::Vec3 eye, bool expected,
    vve::Vec3 target={0,0,0}) {
    render.setCamera(vve::Camera::lookAt(vve::Position{.value=eye}, vve::Position{.value=target}));
    if (!engine.step()) { return false; }
    const auto pixels = render.captureFrameLinear(window);
    if (!pixels || pixels->size() != imageSide * imageSide) { return false; }
    std::size_t covered{};
    for (std::uint32_t y=imageSide/2-3; y<imageSide/2+3; ++y) {
        for (std::uint32_t x=imageSide/2-3; x<imageSide/2+3; ++x) {
            if ((*pixels)[y*imageSide+x].x > 0.2F) { ++covered; }
        }
    }
    const bool correct = expected ? covered==36 : covered==0;
    std::println("[WebGpuCullingTests] case={} covered={} expected_visible={} passed={}", name, covered, expected, correct);
    if (!correct) { (void)render.captureFrameToPng(directory / (std::string{name} + ".png")); }
    return correct;
}
} // namespace

/// @brief Runs the same independent visibility cases with the public forward or deferred renderer.
int main(int argc, char **argv) try {
    using namespace vve;
    bool deferred{};
    for (int i=1;i<argc;++i) {
        if (std::string_view{argv[i]}=="deferred") { deferred=true; }
    }
    const auto directory = std::filesystem::path{VVE_CULLING_TMP_DIR} / (deferred ? "deferred" : "forward");
    std::filesystem::create_directories(directory);
    auto engine = EngineBuilder<>{}.applicationName("WebGpuCullingTests")
        .addWindow(WindowSetup{}.id("main").title("Culling regression").extent({imageSide,imageSide}).visible(false)).build();
    if (!engine.init()) { return 1; }
    auto world = engine.world();
    auto &render = world.get<RenderSystem>();
    auto &assets = world.get<AssetSystem>();
    const auto window = world.get<WindowSystem>().findWindow("main");
    if (!window || !render.setRendererBackend(deferred ? RendererBackend::deferred : RendererBackend::forward)) { return 2; }
    const auto handle = window->handle();
    std::size_t checks{}, failures{};
    // Imported material sidedness applies independently to opaque, masked and blended triangle passes.
    for (const auto mode : {"OPAQUE", "MASK", "BLEND", "BLEND_OPAQUE"}) {
        for (const bool doubleSided : {false,true}) {
            for (const bool mirrored : {false,true}) {
                render.clearScene();
                render.setBackgroundColor(LinearColor{.value={0,0,0}});
                const auto scene = assets.loadScene(triangleFixture(directory,doubleSided,mode,mirrored));
                if (!scene) { return 3; }
                const auto instance = render.instantiateScene(*scene);
                const auto objects = instance ? render.sceneInstanceObjects(*instance) : std::expected<Vector<RenderObjectHandle>,Error>{std::unexpected(Error::missing_object)};
                if (!objects || objects->size()!=1 || !render.setObjectUnlit(objects->front(),true)) { return 4; }
                for (const bool front : {true,false}) {
                    const auto name=std::format("{}-double{}-mirror{}-front{}",mode,doubleSided,mirrored,front);
                    const bool correct=checkVisibility(engine,render,handle,directory,name,{0,0,front ? 3.F : -3.F},front || doubleSided);
                    ++checks; failures += !correct;
                }
            }
        }
    }
    // Opaque texels in one BLEND mesh must keep the nearer face even when the rear triangle comes last.
    render.clearScene(); render.setBackgroundColor(LinearColor{.value={0,0,0}});
    const auto overlapScene=assets.loadScene(overlappingFixture(directory));
    if (!overlapScene) { return 4; }
    const auto overlap=render.instantiateScene(*overlapScene);
    const auto overlapObjects=overlap ? render.sceneInstanceObjects(*overlap) : std::expected<Vector<RenderObjectHandle>,Error>{std::unexpected(Error::missing_object)};
    if (!overlapObjects || overlapObjects->size()!=1 || !render.setObjectUnlit(overlapObjects->front(),true)) { return 4; }
    const bool overlapCorrect=checkVisibility(engine,render,handle,directory,"opaque-BLEND-near-before-far",{0,0,3},true);
    ++checks; failures += !overlapCorrect;
    // The sea stays physically behind the castle through the low/raised/close camera sequence.
    const std::array seaEyes{Vec3{0,4,10},Vec3{0,12,10},Vec3{0,20,1}};
    for (std::size_t view=0;view<seaEyes.size();++view) {
        const bool correct=checkSeaOrder(engine,render,assets,handle,directory,std::format("sea-behind-opaque-castle-{}",view),seaEyes[view],false);
        ++checks; failures += !correct;
    }
    const bool partialCorrect=checkSeaOrder(engine,render,assets,handle,directory,"sea-behind-partial-castle",seaEyes.front(),true);
    ++checks; failures += !partialCorrect;
    // Generated closed meshes must face outward under either handedness and from all six axes.
    for (const bool sphere : {false,true}) {
        for (const bool mirrored : {false,true}) {
            render.clearScene();
            render.setBackgroundColor(LinearColor{.value={0,0,0}});
            const Transform transform{.scale={.value={mirrored ? -1.F : 1.F,1,1}}};
            const auto object=sphere ? render.addSphere(0.75F,LinearColor{.value={1,.6F,0}},transform)
                : render.addCuboid({-.75F,-.75F,-.75F},{.75F,.75F,.75F},LinearColor{.value={1,.6F,0}},transform);
            if (!object || !render.setObjectUnlit(*object,true)) { return 5; }
            std::size_t side{};
            for (const Vec3 eye : {Vec3{3,0,0},Vec3{-3,0,0},Vec3{0,3,0},Vec3{0,-3,0},Vec3{0,0,3},Vec3{0,0,-3}}) {
                const auto name=std::format("{}-mirror{}-side{}",sphere ? "sphere" : "cuboid",mirrored,side++);
                const bool correct=checkVisibility(engine,render,handle,directory,name,eye,true);
                ++checks; failures += !correct;
            }
            // Seeing a closed primitive from inside reveals reversed faces even when its far wall hides the outside error.
            const auto inside=std::format("{}-mirror{}-inside",sphere ? "sphere" : "cuboid",mirrored);
            const bool correct=checkVisibility(engine,render,handle,directory,inside,{0,0,0},false,{0,0,-1});
            ++checks; failures += !correct;
        }
    }
    // A plane has a known +Y front face, making a global front-face reversal immediately observable.
    for (const bool mirrored : {false,true}) {
        render.clearScene();
        render.setBackgroundColor(LinearColor{.value={0,0,0}});
        const auto plane=render.addPlane({1,1},LinearColor{.value={1,.6F,0}},Transform{.scale={.value={mirrored ? -1.F : 1.F,1,1}}});
        if (!plane || !render.setObjectUnlit(*plane,true)) { return 5; }
        for (const bool front : {true,false}) {
            const auto name=std::format("plane-mirror{}-front{}",mirrored,front);
            const bool correct=checkVisibility(engine,render,handle,directory,name,{0,front ? 3.F : -3.F,0},front);
            ++checks; failures += !correct;
        }
    }
    // One PPM texel supplies deterministic opaque sprite and inward-sky controls through normal asset loading.
    const auto texture=directory / "yellow.ppm";
    {
        std::ofstream image(texture,std::ios::binary);
        image << "P6\n1 1\n255\n";
        const std::array<unsigned char,3> pixel{255,153,0};
        image.write(reinterpret_cast<const char *>(pixel.data()),pixel.size());
        if (!image) { return 5; }
    }
    render.clearScene(); render.setBackgroundColor(LinearColor{.value={0,0,0}});
    if (!render.addSprite({2,2},texture)) { return 5; }
    for (const float side : {3.F,-3.F}) {
        const bool correct=checkVisibility(engine,render,handle,directory,std::format("sprite-eye{}",side),{0,0,side},true);
        ++checks; failures += !correct;
    }
    render.clearScene(); render.setBackgroundColor(LinearColor{.value={0,0,0}});
    if (!render.setSkybox(texture)) { return 5; }
    for (const float side : {1.F,-1.F}) {
        const bool correct=checkVisibility(engine,render,handle,directory,std::format("inward-sky{}",side),{0,0,0},true,{0,0,side});
        ++checks; failures += !correct;
    }
    const auto errors=render.validationErrorCount();
    std::println("[WebGpuCullingTests] backend={} checks={} failures={} validation_errors={}",deferred ? "deferred" : "forward",checks,failures,errors);
    return failures || errors ? 6 : 0;
} catch (const std::exception &error) {
    std::cerr << "[WebGpuCullingTests] " << error.what() << '\n';
    return 7;
}
