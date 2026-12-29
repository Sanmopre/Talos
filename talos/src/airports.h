#pragma once

#include "flight/airports.h"

#include "ig_interface/airports.stl.h"

#include "sen/core/obj/native_object.h"
#include "sen/core/obj/subscription.h"
#include "sen/kernel/component_api.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace talos {

// Knows the runways of the world: from the AirportManager of Iris, whose heights are those of the ground that it shows, or else from our own file.
class Airports {
public:
    // Gets the airport, or nothing if there is none with that code.
    using Then = std::function<void(const flight::Airport*)>;

    // The answers of Iris arrive in the thread of `owner`, and no more once that is gone. It has to own this.
    Airports(sen::kernel::KernelApi& api, sen::NativeObject& owner, const std::string& bus, const std::string& file);
    SEN_NOCOPY_NOMOVE(Airports)

    // Asks Iris and falls back on our own file, also when Iris takes too long. Without Iris `then` is called before this returns.
    void ask(const std::string& code, Then then);
    bool connected() const { return !managers_->list.getObjects().empty(); }
    void update(double seconds);

    // What is in our own file.
    const flight::AirportBook& book() const { return book_; }

private:
    struct Question {
        std::string code;
        Then then; // empty once it is answered
        double left;
    };

    sen::NativeObject& owner_;
    flight::AirportBook book_;
    std::shared_ptr<sen::Subscription<ig_interface::AirportManagerInterface>> managers_;
    std::vector<std::shared_ptr<Question>> questions_;
};

} // namespace talos
