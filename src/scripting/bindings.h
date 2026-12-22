#pragma once

#include <angelscript.h>
#include <cmath>
#include <type_traits>

namespace op::script {

struct Vec2 {
    float x;
    float y;

    float Length() const { return std::sqrt(x * x + y * y); }
};

struct Vec3 {
    float x;
    float y;
    float z;

    float Length() const { return std::sqrt(x * x + y * y + z * z); }
};

struct Vec4 {
    float x;
    float y;
    float z;
    float w;
};

static_assert(std::is_trivial_v<Vec2> && std::is_standard_layout_v<Vec2>);
static_assert(std::is_trivial_v<Vec3> && std::is_standard_layout_v<Vec3>);
static_assert(std::is_trivial_v<Vec4> && std::is_standard_layout_v<Vec4>);

void RegisterCoreBindings(asIScriptEngine* engine);
void RegisterUIBindings(asIScriptEngine* engine);
void RegisterGameBindings(asIScriptEngine* engine);
void RegisterNetBindings(asIScriptEngine* engine);

} // namespace op::script
