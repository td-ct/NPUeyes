#include <npe/landmarks.hpp>

#include <algorithm>
#include <cmath>

namespace npe {

float distance(const Point2f& a, const Point2f& b) {
    const float dx = a.x - b.x;
    const float dy = a.y - b.y;
    return std::sqrt(dx * dx + dy * dy);
}

namespace lm {
namespace {

double verticalDistance(const Point2f& a, const Point2f& b) {
    return std::abs(static_cast<double>(a.y) - static_cast<double>(b.y));
}

double meanEyebrowY(const FaceLandmarks& face, const std::size_t (&indices)[5]) {
    double sum = 0.0;
    for (const std::size_t index : indices) {
        sum += face[index].y;
    }
    return sum / 5.0;
}

double meanEyeY(const Point2f& top0, const Point2f& top1, const Point2f& bottom0,
                const Point2f& bottom1) {
    return (static_cast<double>(top0.y) + top1.y + bottom0.y + bottom1.y) / 4.0;
}

}  // namespace

double interOcularDistance(const FaceLandmarks& face) {
    return distance(face[kRightEyeInner], face[kLeftEyeInner]);
}

double eyeAspectRatio(const Point2f& outer, const Point2f& top0, const Point2f& top1,
                      const Point2f& inner, const Point2f& bottom0, const Point2f& bottom1) {
    const double horizontal = distance(outer, inner);
    if (horizontal <= 1e-6) {
        return 0.0;
    }
    const double vertical = (verticalDistance(top0, bottom0) + verticalDistance(top1, bottom1) +
                             verticalDistance(top0, bottom1)) /
                            3.0;
    return vertical / horizontal;
}

double rightEyeAspectRatio(const FaceLandmarks& face) {
    return eyeAspectRatio(face[kRightEyeOuter], face[kRightEyeTop0], face[kRightEyeTop1],
                          face[kRightEyeInner], face[kRightEyeBottom0], face[kRightEyeBottom1]);
}

double leftEyeAspectRatio(const FaceLandmarks& face) {
    return eyeAspectRatio(face[kLeftEyeOuter], face[kLeftEyeTop0], face[kLeftEyeTop1],
                          face[kLeftEyeInner], face[kLeftEyeBottom0], face[kLeftEyeBottom1]);
}

namespace {

Point2f irisOffset(const FaceLandmarks& face, std::size_t outer, std::size_t inner,
                   std::size_t irisCenter) {
    // Reference point: midpoint of the eye corners.
    const Point2f cornerMid = midpoint(face[outer], face[inner]);
    // Normalize by inter-ocular distance instead of eye width/height.
    // Eye dimensions change significantly with head rotation (foreshortening),
    // which corrupted gaze values during calibration when the user turned
    // their head toward a target. Inter-ocular distance is far more stable.
    const double scale = interOcularDistance(face);
    if (scale <= 1e-6) {
        return {0.0F, 0.0F};
    }
    const Point2f delta = face[irisCenter] - cornerMid;
    return {static_cast<float>(delta.x / scale), static_cast<float>(delta.y / scale)};
}

}  // namespace

Point2f rightIrisOffset(const FaceLandmarks& face) {
    return irisOffset(face, kRightEyeOuter, kRightEyeInner, kRightIrisCenter);
}

Point2f leftIrisOffset(const FaceLandmarks& face) {
    return irisOffset(face, kLeftEyeOuter, kLeftEyeInner, kLeftIrisCenter);
}

double rightEyebrowRaise(const FaceLandmarks& face) {
    const double scale = interOcularDistance(face);
    if (scale <= 1e-6) {
        return 0.0;
    }
    const double browY = meanEyebrowY(face, kRightEyebrow);
    const double eyeY = meanEyeY(face[kRightEyeTop0], face[kRightEyeTop1], face[kRightEyeBottom0],
                                 face[kRightEyeBottom1]);
    return (eyeY - browY) / scale;
}

double leftEyebrowRaise(const FaceLandmarks& face) {
    const double scale = interOcularDistance(face);
    if (scale <= 1e-6) {
        return 0.0;
    }
    const double browY = meanEyebrowY(face, kLeftEyebrow);
    const double eyeY = meanEyeY(face[kLeftEyeTop0], face[kLeftEyeTop1], face[kLeftEyeBottom0],
                                 face[kLeftEyeBottom1]);
    return (eyeY - browY) / scale;
}

HeadPose estimateHeadPose(const FaceLandmarks& face) {
    HeadPose pose;
    const double scale = interOcularDistance(face);
    if (scale <= 1e-6) {
        return pose;
    }
    // Eye midpoint between the two inner corners (stable against expression).
    const Point2f eyeMid = midpoint(face[kRightEyeInner], face[kLeftEyeInner]);
    const Point2f nose = face[kNoseTip];
    // Yaw: horizontal nose offset. In the mirrored selfie view, the nose
    // moves image-right when the user turns their head to THEIR right.
    pose.yaw = (static_cast<double>(nose.x) - static_cast<double>(eyeMid.x)) / scale;
    // Pitch: vertical nose offset relative to the eye line. When the head
    // tilts down, the nose drops below the eye line (larger y in image
    // coordinates). Positive pitch = looking down.
    pose.pitch = (static_cast<double>(nose.y) - static_cast<double>(eyeMid.y)) / scale;
    pose.valid = true;
    return pose;
}

}  // namespace lm
}  // namespace npe
