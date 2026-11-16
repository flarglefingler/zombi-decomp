#pragma once

#include <string>
#include <string_view>

#include "Rabbids/Reflection/Reflection.h"
#include "Gear/Logging/Log.h"
#include "Gear/Math/Math.h"

// Reads the gamecode's reflected fields for the rabbids:: classes. Every tuning value comes from
// the data (the instance over its class defaults); a field that is missing from both is an error
// in our reading, logged, and read as 0.
namespace Rabbids {

class Tuning {
public:
    Tuning(const reflx::View& view, std::string_view what) : view_(view), what_(what) {}

    f32 f(const char* name) const { return get(view_.f32Field(name), name, 0.0f); }
    i32 i(const char* name) const { return get(view_.i32Field(name), name, 0); }
    u32 u(const char* name) const { return get(view_.u32Field(name), name, 0u); }
    bool b(const char* name) const { return get(view_.boolField(name), name, false); }
    Gear::Vec3 v(const char* name) const { return get(view_.vec3Field(name), name, Gear::Vec3{}); }

    // A curve or object key; 0 when the data says null.
    u32 key(const char* name) const { return get(view_.keyField(name), name, 0u); }

    const reflx::View& view() const { return view_; }

private:
    template <class T>
    T get(const std::optional<T>& value, const char* name, T fallback) const {
        if (value) return *value;
        Gear::logCoded("Rabbids", Gear::Severity::Error, 9003, "%s: no field %s in the reflection data", what_.c_str(),
                       name);
        return fallback;
    }

    reflx::View view_;
    std::string what_;
};

}  // namespace Rabbids
