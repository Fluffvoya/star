#include "animation/sprite_animation.hpp"
#include "input/input_actions.hpp"
#include "sample_content.hpp"

#include <fstream>
#include <iostream>

int main(int argc, char **argv) {
    using namespace star;
    if (argc < 4 || argc % 2 != 0) {
        std::cerr << "Usage: star-sample-pack <pak> <asset-name> <path>...\n";
        return 2;
    }
    std::vector<MappedFile> files;
    std::vector<std::vector<std::byte>> cooked;
    std::vector<PakInputAsset> assets;
    for (int i = 2; i < argc; i += 2) {
        auto source = MappedFile::open(argv[i + 1]);
        if (!source) {
            std::cerr << "Cannot read " << argv[i + 1] << '\n';
            return 1;
        }
        const std::string_view name = argv[i];
        const auto bytes = source->getBytes();
        if (name.ends_with(".yaml")) {
            const auto document = serialization::readYaml({reinterpret_cast<const char *>(bytes.data()), bytes.size()});
            const bool actions = name.ends_with("-input.yaml");
            if (!document ||
                (actions ? !input::InputActions::readArchive(*document) : !readSpriteAnimation(*document))) {
                std::cerr << "Invalid sample asset: " << argv[i + 1] << '\n';
                return 1;
            }
            auto binary = serialization::writeBinary(*document);
            if (!binary) {
                std::cerr << "Cannot encode " << name << '\n';
                return 1;
            }
            cooked.push_back(std::move(*binary));
            assets.push_back(
                {sample::sampleFileGuid(name), actions ? "InputActions" : "SpriteAnimation", cooked.back(), {}});
            continue;
        }
        assets.push_back({sample::sampleFileGuid(name), "SampleFile", bytes, {}});
        files.push_back(std::move(*source));
    }
    const auto pak = writePak(assets, parsePakGameVersion(STAR_SAMPLE_VERSION));
    if (!pak) {
        std::cerr << "Cannot encode sample Pak\n";
        return 1;
    }
    std::ofstream output(argv[1], std::ios::binary);
    output.write(reinterpret_cast<const char *>(pak->data()), static_cast<std::streamsize>(pak->size()));
    output.close();
    return output ? 0 : 1;
}
