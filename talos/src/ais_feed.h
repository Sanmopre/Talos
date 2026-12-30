#pragma once

#include "stl/talos/surface.stl.h"

#include <memory>
#include <string>
#include <vector>

namespace talos {

// Listens to an AIS receiver in a thread of its own: connects to it and tries again when it is gone, or takes what it sends to a port.
class AisListener {
public:
    // Throws if the settings make no sense.
    explicit AisListener(const AisFeed& feed);
    ~AisListener();
    AisListener(const AisListener&) = delete;
    AisListener& operator=(const AisListener&) = delete;

    std::vector<std::string> takeLines();
    bool connected() const;
    std::string problem() const;

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace talos
