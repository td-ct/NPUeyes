#pragma once

#include <array>
#include <cstddef>

namespace npe {

struct Point2f {
    float x = 0.0F;
    float y = 0.0F;
};

inline Point2f operator+(const Point2f& a, const Point2f& b) {
    return {a.x + b.x, a.y + b.y};
}

inline Point2f operator-(const Point2f& a, const Point2f& b) {
    return {a.x - b.x, a.y - b.y};
}

inline Point2f operator/(const Point2f& p, float scalar) {
    return {p.x / scalar, p.y / scalar};
}

inline Point2f midpoint(const Point2f& a, const Point2f& b) {
    return {(a.x + b.x) * 0.5F, (a.y + b.y) * 0.5F};
}

float distance(const Point2f& a, const Point2f& b);

// MediaPipe Face Mesh layout with iris refinement: 478 landmarks.
// All indices used by NPUeyes are named constants in landmarks.hpp.
inline constexpr std::size_t kLandmarkCount = 478;

struct FaceLandmarks {
    std::array<Point2f, kLandmarkCount> points{};

    const Point2f& operator[](std::size_t index) const {
        return points[index];
    }
    Point2f& operator[](std::size_t index) {
        return points[index];
    }
};

// Normalized gaze direction in eye space. x/y are roughly in [-1, 1]:
// negative x = looking towards the subject's right (image left on a
// non-mirrored camera image), negative y = looking up.
struct GazeSample {
    double x = 0.0;
    double y = 0.0;
    bool valid = false;
};

// Coarse head pose estimated from face landmarks. Both values are
// normalized by the inter-ocular distance so they are scale-invariant.
// yaw:   positive = head turned to the user's right (image right in the
//        mirrored selfie view), negative = turned left.
// pitch: positive = head tilted down, negative = tilted up.
struct HeadPose {
    double yaw = 0.0;
    double pitch = 0.0;
    bool valid = false;
};

// A screen target in normalized screen coordinates ([0,1] x [0,1]).
struct ScreenPoint {
    double x = 0.0;
    double y = 0.0;
};

}
