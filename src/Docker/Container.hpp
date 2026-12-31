#pragma once

#include <string>

namespace scalebench {

class Network {
public:
    Network();
    Network(const Network&) = delete;
    Network& operator=(const Network&) = delete;
    ~Network();
    const std::string& id() const { return id_; }
private:
    std::string id_;
};

// Own exactly one container
class Container {
public:
    Container(const std::string& image, int port, const Network* network = nullptr, const std::string& alias = {});
    Container(const Container&) = delete;
    Container& operator=(const Container&) = delete;
    ~Container();

    std::string url(int port, const std::string& path) const;
    const std::string& id() const { return id_; }
    void remove();

private:
    std::string id_;
};

}
