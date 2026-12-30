#pragma once

#include "sen/core/meta/enum_type.h"
#include "sen/core/meta/type_traits.h"

#include <stdexcept>
#include <string>

namespace talos {

// The value of an enum by the name that it has in the FOM.
template <typename T>
T byName(const std::string& name)
{
    const auto* e = sen::MetaTypeTrait<T>::meta()->getEnumFromName(name);
    if (!e) throw std::invalid_argument("'" + name + "' is not in " + std::string(sen::MetaTypeTrait<T>::meta()->getName()));
    return static_cast<T>(e->key);
}

} // namespace talos
