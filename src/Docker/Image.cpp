#include "Image.hpp"
#include "System/Command.hpp"

#include <iostream>
#include <random>

namespace scalebench {

Image::Image(std::FILE& context) {
    std::random_device random;
    tag_ = "scalebench-local:" + std::to_string(random()) + "-" + std::to_string(random());
    run_command({"docker", "build", "--quiet", "--tag", tag_, "-"}, &context);
}

Image::~Image() {
    try {
        command_output({"docker", "image", "rm", tag_});
    } catch (const std::exception& e) {
        std::cerr << "Cleanup failed for " << tag_ << ": " << e.what() << '\n';
    }
}

}
