#pragma once

#include <cstdio>
#include <string>

namespace scalebench {

// Own the temporary tag, not the build context.
class Image {
public:
    explicit Image(std::FILE& context);
    Image(const Image&) = delete;
    Image& operator=(const Image&) = delete;
    ~Image();

    const std::string& tag() const { return tag_; }

private:
    std::string tag_;
};

}
