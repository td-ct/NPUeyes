#pragma once

#include <cstddef>

#include <npe/types.hpp>

namespace npe::lm {

// MediaPipe Face Mesh (478 landmarks with iris) index constants.
// Naming follows the subject's anatomy, not the image side: on a
// non-mirrored camera image the subject's right eye appears on the
// left half of the image. The Win32 app mirrors the camera image
// before inference, so image-left always equals subject-left there.

// Right eye (subject's right) contour and EAR points.
inline constexpr std::size_t kRightEyeOuter = 33;
inline constexpr std::size_t kRightEyeInner = 133;
inline constexpr std::size_t kRightEyeTop0 = 159;
inline constexpr std::size_t kRightEyeTop1 = 160;
inline constexpr std::size_t kRightEyeBottom0 = 145;
inline constexpr std::size_t kRightEyeBottom1 = 144;
inline constexpr std::size_t kRightEyeTop2 = 158;
inline constexpr std::size_t kRightEyeBottom2 = 153;

// Left eye (subject's left) contour and EAR points.
inline constexpr std::size_t kLeftEyeOuter = 263;
inline constexpr std::size_t kLeftEyeInner = 362;
inline constexpr std::size_t kLeftEyeTop0 = 386;
inline constexpr std::size_t kLeftEyeTop1 = 387;
inline constexpr std::size_t kLeftEyeBottom0 = 374;
inline constexpr std::size_t kLeftEyeBottom1 = 373;
inline constexpr std::size_t kLeftEyeTop2 = 385;
inline constexpr std::size_t kLeftEyeBottom2 = 380;

// Iris centers and contour rings (4 points each).
inline constexpr std::size_t kRightIrisCenter = 473;
inline constexpr std::size_t kRightIrisRing[4] = {474, 475, 476, 477};
inline constexpr std::size_t kLeftIrisCenter = 468;
inline constexpr std::size_t kLeftIrisRing[4] = {469, 470, 471, 472};

// Mouth. Corners: 61 = subject's right corner, 291 = subject's left.
inline constexpr std::size_t kMouthCornerRight = 61;
inline constexpr std::size_t kMouthCornerLeft = 291;
inline constexpr std::size_t kUpperLipTop = 0;      // outer upper lip middle
inline constexpr std::size_t kLowerLipBottom = 17;  // outer lower lip middle
inline constexpr std::size_t kInnerUpperLip = 13;   // inner lip, top middle
inline constexpr std::size_t kInnerLowerLip = 14;   // inner lip, bottom middle
inline constexpr std::size_t kUpperLipLeft = 37;
inline constexpr std::size_t kUpperLipRight = 267;
inline constexpr std::size_t kLowerLipLeft = 84;
inline constexpr std::size_t kLowerLipRight = 314;

// Eyebrows (five points each, medial to lateral).
inline constexpr std::size_t kRightEyebrow[5] = {63, 105, 66, 107, 70};
inline constexpr std::size_t kLeftEyebrow[5] = {293, 334, 296, 336, 300};

// Face frame points used for scale normalization and rough head pose.
inline constexpr std::size_t kNoseTip = 1;
inline constexpr std::size_t kChin = 152;
inline constexpr std::size_t kForehead = 10;
inline constexpr std::size_t kFaceLeft = 234;
inline constexpr std::size_t kFaceRight = 454;

// Scale reference: distance between the eye inner corners is stable
// against expression changes, unlike mouth or eyebrow distances.
double interOcularDistance(const FaceLandmarks& face);

// Eye aspect ratio after the classic 6-point formula, normalized to an
// open eye value around 0.3. Returns 0 for degenerate eye geometry.
double eyeAspectRatio(const Point2f& outer, const Point2f& top0, const Point2f& top1,
                      const Point2f& inner, const Point2f& bottom0, const Point2f& bottom1);

double rightEyeAspectRatio(const FaceLandmarks& face);
double leftEyeAspectRatio(const FaceLandmarks& face);

// Iris center relative to the eye corner midpoint, normalized by eye
// width (x) and eye height (y). Values near 0 mean centered iris.
Point2f rightIrisOffset(const FaceLandmarks& face);
Point2f leftIrisOffset(const FaceLandmarks& face);

// Vertical eyebrow-to-eye distance normalized by the inter-ocular distance.
double rightEyebrowRaise(const FaceLandmarks& face);
double leftEyebrowRaise(const FaceLandmarks& face);

// Coarse head pose from landmark geometry. Yaw is the horizontal nose
// offset from the eye midpoint; pitch is the vertical nose offset.
// Both normalized by inter-ocular distance. Not a full solvePnP pose --
// sufficient for 8-direction head gestures.
HeadPose estimateHeadPose(const FaceLandmarks& face);

}
