#pragma once

#include <string>

namespace scalebench {

// Own exactly one container
class Container {
public:
    Container(const std::string& image, int port);
    Container(const Container&) = delete;
    Container& operator=(const Container&) = delete;
    ~Container();

    std::string url(int port, const std::string& path) const;
    void remove();

private:
    std::string id_;
};

}
