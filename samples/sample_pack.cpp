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
    std::vector<PakInputAsset> assets;
    for (int i = 2; i < argc; i += 2) {
        auto source = MappedFile::open(argv[i + 1]);
        if (!source) {
            std::cerr << "Cannot read " << argv[i + 1] << '\n';
            return 1;
        }
        assets.push_back({sample::sampleFileGuid(argv[i]), "SampleFile", source->getBytes(), {}});
        files.push_back(std::move(*source));
    }
    const auto pak = writePak(assets);
    if (!pak) {
        std::cerr << "Cannot encode sample Pak\n";
        return 1;
    }
    std::ofstream output(argv[1], std::ios::binary);
    output.write(reinterpret_cast<const char *>(pak->data()), static_cast<std::streamsize>(pak->size()));
    output.close();
    return output ? 0 : 1;
}
