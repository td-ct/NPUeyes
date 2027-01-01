#include <npe/actions.hpp>
#include <npe/calibration.hpp>
#include <npe/dependency_catalog.hpp>
#include <npe/download.hpp>
#include <npe/filter.hpp>
#include <npe/gaze.hpp>
#include <npe/geometry.hpp>
#include <npe/json.hpp>
#include <npe/landmarks.hpp>
#include <npe/mimic.hpp>
#include <npe/profile.hpp>
#include <npe/sha256.hpp>

#include <cmath>
#include <filesystem>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        throw std::runtime_error("Check failed at line " + std::to_string(line) + ": " + expression);
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

void checkNear(double actual, double expected, double tolerance = 1e-9) {
    if (std::abs(actual - expected) > tolerance) {
        throw std::runtime_error("Expected " + std::to_string(expected) + ", got " +
                                 std::to_string(actual));
    }
}

// Synthetic neutral face in pixel coordinates. Geometry is chosen so the
// normalized metrics hit exact, easy-to-assert values:
//   inter-ocular distance = 80, eye width = 40, open EAR = 0.30
//   mouth width = 80 (mouthWidth = 1.0), inner lip distance = 10 (mouthOpen = 0.125)
//   eyebrow raise = (200 - 170) / 80 = 0.375
npe::FaceLandmarks makeNeutralFace() {
    npe::FaceLandmarks face;
    for (auto& point : face.points) {
        point = {320.0F, 240.0F};
    }
    using namespace npe::lm;

    face[kRightEyeOuter] = {240.0F, 200.0F};
    face[kRightEyeInner] = {280.0F, 200.0F};
    face[kRightEyeTop0] = {250.0F, 194.0F};
    face[kRightEyeTop1] = {260.0F, 194.0F};
    face[kRightEyeBottom0] = {250.0F, 206.0F};
    face[kRightEyeBottom1] = {260.0F, 206.0F};
    face[kRightIrisCenter] = {260.0F, 200.0F};

    face[kLeftEyeOuter] = {400.0F, 200.0F};
    face[kLeftEyeInner] = {360.0F, 200.0F};
    face[kLeftEyeTop0] = {390.0F, 194.0F};
    face[kLeftEyeTop1] = {380.0F, 194.0F};
    face[kLeftEyeBottom0] = {390.0F, 206.0F};
    face[kLeftEyeBottom1] = {380.0F, 206.0F};
    face[kLeftIrisCenter] = {380.0F, 200.0F};

    face[kMouthCornerRight] = {280.0F, 300.0F};
    face[kMouthCornerLeft] = {360.0F, 300.0F};
    face[kInnerUpperLip] = {320.0F, 295.0F};
    face[kInnerLowerLip] = {320.0F, 305.0F};
    face[kUpperLipRight] = {285.0F, 290.0F};
    face[kLowerLipRight] = {285.0F, 310.0F};
    face[kUpperLipLeft] = {355.0F, 290.0F};
    face[kLowerLipLeft] = {355.0F, 310.0F};

    for (const std::size_t index : kRightEyebrow) {
        face[index] = {260.0F, 170.0F};
    }
    for (const std::size_t index : kLeftEyebrow) {
        face[index] = {380.0F, 170.0F};
    }
    return face;
}

void setRightEyeOpenness(npe::FaceLandmarks& face, float topY, float bottomY) {
    using namespace npe::lm;
    face[kRightEyeTop0].y = topY;
    face[kRightEyeTop1].y = topY;
    face[kRightEyeBottom0].y = bottomY;
    face[kRightEyeBottom1].y = bottomY;
}

void setLeftEyeOpenness(npe::FaceLandmarks& face, float topY, float bottomY) {
    using namespace npe::lm;
    face[kLeftEyeTop0].y = topY;
    face[kLeftEyeTop1].y = topY;
    face[kLeftEyeBottom0].y = bottomY;
    face[kLeftEyeBottom1].y = bottomY;
}

void testNeutralMetrics() {
    const npe::FaceLandmarks face = makeNeutralFace();
    const npe::MimicMetrics metrics = npe::computeMimicMetrics(face);
    CHECK(metrics.valid);
    checkNear(metrics.rightEar, 0.30, 1e-6);
    checkNear(metrics.leftEar, 0.30, 1e-6);
    checkNear(metrics.mouthOpen, 0.125, 1e-6);
    checkNear(metrics.mouthWidth, 1.0, 1e-6);
    checkNear(metrics.smile, 0.0, 1e-6);
    checkNear(metrics.browRight, 0.375, 1e-6);
    checkNear(metrics.browLeft, 0.375, 1e-6);

    const npe::GestureStates states = npe::detectGestures(metrics, npe::MimicThresholds{});
    CHECK(!states.blinkRight && !states.blinkLeft);
    CHECK(!states.mouthOpen && !states.smile);
    CHECK(!states.mouthCornerRight && !states.mouthCornerLeft);
    CHECK(!states.eyebrowsUp && !states.shock);
}

void testBlinkDetection() {
    npe::FaceLandmarks face = makeNeutralFace();
    setRightEyeOpenness(face, 200.0F, 200.0F);  // right eye closed
    const npe::MimicMetrics metrics = npe::computeMimicMetrics(face);
    checkNear(metrics.rightEar, 0.0, 1e-6);
    const npe::GestureStates states = npe::detectGestures(metrics, npe::MimicThresholds{});
    CHECK(states.blinkRight);
    CHECK(!states.blinkLeft);
}

void testMouthOpen() {
    npe::FaceLandmarks face = makeNeutralFace();
    face[npe::lm::kInnerLowerLip].y = 340.0F;  // inner lip distance 45 -> 45/80 > 0.35
    const npe::GestureStates states =
        npe::detectGestures(npe::computeMimicMetrics(face), npe::MimicThresholds{});
    CHECK(states.mouthOpen);
    CHECK(!states.shock);
}

void testSmile() {
    npe::FaceLandmarks face = makeNeutralFace();
    face[npe::lm::kMouthCornerRight] = {270.0F, 290.0F};
    face[npe::lm::kMouthCornerLeft] = {370.0F, 290.0F};
    const npe::MimicMetrics metrics = npe::computeMimicMetrics(face);
    CHECK(metrics.smile > 0.04);
    CHECK(metrics.mouthWidth > 1.15 * 0.95);
    const npe::GestureStates states = npe::detectGestures(metrics, npe::MimicThresholds{});
    CHECK(states.smile);
    CHECK(!states.mouthCornerRight && !states.mouthCornerLeft);
}

void testUnilateralMouthCorner() {
    npe::FaceLandmarks face = makeNeutralFace();
    face[npe::lm::kMouthCornerRight].y = 285.0F;  // only the right corner twitches
    const npe::MimicMetrics metrics = npe::computeMimicMetrics(face);
    const npe::GestureStates states = npe::detectGestures(metrics, npe::MimicThresholds{});
    CHECK(states.mouthCornerRight);
    CHECK(!states.mouthCornerLeft);
    CHECK(!states.smile);  // mouth not widened
}

void testEyebrowsAndShock() {
    npe::FaceLandmarks face = makeNeutralFace();
    for (const std::size_t index : npe::lm::kRightEyebrow) {
        face[index].y = 150.0F;
    }
    for (const std::size_t index : npe::lm::kLeftEyebrow) {
        face[index].y = 150.0F;
    }
    npe::GestureStates states =
        npe::detectGestures(npe::computeMimicMetrics(face), npe::MimicThresholds{});
    CHECK(states.eyebrowsUp);
    CHECK(!states.shock);  // eyes not wide, mouth closed

    setRightEyeOpenness(face, 190.0F, 210.0F);  // EAR 0.5 -> ratio 1.67 > 1.15
    setLeftEyeOpenness(face, 190.0F, 210.0F);
    face[npe::lm::kInnerLowerLip].y = 340.0F;
    states = npe::detectGestures(npe::computeMimicMetrics(face), npe::MimicThresholds{});
    CHECK(states.shock);
}

void testGazeEstimation() {
    npe::FaceLandmarks face = makeNeutralFace();
    npe::GazeSample sample = npe::estimateGaze(face, 0.30, 0.30, 0.65, 0.30);
    CHECK(sample.valid);
    checkNear(sample.x, 0.0, 1e-6);
    checkNear(sample.y, 0.0, 1e-6);

    // Both irises 8 px towards the subject's left: offset 8/40 = 0.2.
    face[npe::lm::kRightIrisCenter].x += 8.0F;
    face[npe::lm::kLeftIrisCenter].x += 8.0F;
    sample = npe::estimateGaze(face, 0.30, 0.30, 0.65, 0.30);
    CHECK(sample.valid);
    checkNear(sample.x, 0.2, 1e-6);

    // Both eyes closed: no valid gaze.
    sample = npe::estimateGaze(face, 0.0, 0.0, 0.65, 0.30);
    CHECK(!sample.valid);

    // One eye closed: the open eye alone determines the gaze.
    sample = npe::estimateGaze(face, 0.0, 0.30, 0.65, 0.30);
    CHECK(sample.valid);
    checkNear(sample.x, 0.2, 1e-6);
}

void testCalibrationRecovery() {
    // True mapping used to generate synthetic targets.
    const std::array<double, 6> truth = {100.0, 20.0, 0.5, -15.0, 80.0, 0.25};
    const npe::GazeMapping trueMapping{truth, true};
    const std::vector<npe::GazeSample> gazes = {
        {-0.4, -0.3, true}, {0.4, -0.3, true}, {-0.4, 0.3, true},
        {0.4, 0.3, true},   {0.0, 0.0, true},  {0.1, -0.1, true},
    };
    std::vector<npe::CalibrationPoint> points;
    for (const npe::GazeSample& gaze : gazes) {
        points.push_back({trueMapping.map(gaze), gaze});
    }
    const npe::CalibrationResult result = npe::fitCalibration(points);
    CHECK(result.success);
    CHECK(result.mapping.valid);
    for (std::size_t i = 0; i < 6; ++i) {
        checkNear(result.mapping.coefficients[i], truth[i], 1e-9);
    }
    checkNear(result.meanError, 0.0, 1e-9);
    checkNear(result.maxError, 0.0, 1e-9);

    const npe::ScreenPoint mapped = result.mapping.map(gazes[4]);
    checkNear(mapped.x, 0.5, 1e-9);
    checkNear(mapped.y, 0.25, 1e-9);
}

void testCalibrationResidualsAndFailure() {
    // Noisy targets: fit succeeds but reports residuals.
    std::vector<npe::CalibrationPoint> points;
    const std::vector<npe::GazeSample> gazes = {
        {-0.4, -0.3, true}, {0.4, -0.3, true}, {-0.4, 0.3, true},
        {0.4, 0.3, true},   {0.0, 0.0, true},
    };
    const npe::GazeMapping trueMapping{{{100.0, 20.0, 0.5, -15.0, 80.0, 0.25}}, true};
    double noise = 0.0;
    for (const npe::GazeSample& gaze : gazes) {
        npe::ScreenPoint target = trueMapping.map(gaze);
        target.x += noise;
        noise = noise == 0.0 ? 0.01 : 0.0;
        points.push_back({target, gaze});
    }
    const npe::CalibrationResult noisy = npe::fitCalibration(points);
    CHECK(noisy.success);
    CHECK(noisy.maxError > 0.0);

    // Fewer than 3 valid points cannot determine the affine mapping.
    std::vector<npe::CalibrationPoint> tooFew = {points[0], points[1]};
    CHECK(!npe::fitCalibration(tooFew).success);

    // Collinear gaze samples leave the system singular.
    std::vector<npe::CalibrationPoint> collinear;
    for (int i = 0; i < 5; ++i) {
        const npe::GazeSample gaze{0.1 * i, 0.2 * i, true};
        collinear.push_back({trueMapping.map(gaze), gaze});
    }
    CHECK(!npe::fitCalibration(collinear).success);

    const std::vector<npe::ScreenPoint> targets = npe::defaultCalibrationTargets(0.05);
    CHECK(targets.size() == 5);
    checkNear(targets[4].x, 0.5);
    checkNear(targets[4].y, 0.5);
    checkNear(targets[0].x, 0.05);
    checkNear(targets[0].y, 0.05);
}

void testFilters() {
    npe::EmaFilter ema(0.5);
    checkNear(ema.update(10.0), 10.0);
    checkNear(ema.update(20.0), 15.0);
    checkNear(ema.update(20.0), 17.5);

    npe::OneEuroFilter filter(1.0, 0.02, 1.0);
    npe::ScreenPoint point{0.2, 0.2};
    for (int i = 0; i < 120; ++i) {
        point = filter.update({0.5, 0.5}, 0.001 * i);
    }
    CHECK(std::abs(point.x - 0.5) < 0.05);
    CHECK(std::abs(point.y - 0.5) < 0.05);

    // A steady signal stays steady after convergence.
    const npe::ScreenPoint steady = filter.update({0.5, 0.5}, 1.0);
    CHECK(std::abs(steady.x - point.x) < 1e-6);

    filter.reset();
    const npe::ScreenPoint afterReset = filter.update({0.1, 0.1}, 2.0);
    checkNear(afterReset.x, 0.1);
    checkNear(afterReset.y, 0.1);
}

void testGestureStateMachine() {
    npe::GestureTiming timing;
    timing.activateMs = 100;
    timing.releaseMs = 100;
    timing.cooldownMs = 500;
    npe::GestureStateMachine fsm(timing);
    npe::GestureStates states;

    // Too short: no activation.
    states.blinkRight = true;
    CHECK(fsm.update(states, 0).empty());
    CHECK(fsm.update(states, 50).empty());
    states.blinkRight = false;
    CHECK(fsm.update(states, 80).empty());

    // Held long enough: exactly one activation.
    states.blinkRight = true;
    CHECK(fsm.update(states, 100).empty());
    std::vector<npe::GestureEvent> events = fsm.update(states, 250);
    CHECK(events.size() == 1);
    CHECK(events[0].gesture == npe::Gesture::BlinkRight);
    CHECK(events[0].phase == npe::GesturePhase::Activated);
    CHECK(fsm.update(states, 300).empty());  // no repeated activation

    // Release shorter than releaseMs: still active, no event.
    states.blinkRight = false;
    CHECK(fsm.update(states, 320).empty());
    events = fsm.update(states, 500);
    CHECK(events.size() == 1);
    CHECK(events[0].phase == npe::GesturePhase::Deactivated);

    // Re-activation inside the cooldown (450 ms < 500 ms) is suppressed.
    states.blinkRight = true;
    fsm.update(states, 600);
    CHECK(fsm.update(states, 700).empty());
    // After the cooldown it fires again.
    states.blinkRight = false;
    fsm.update(states, 800);
    fsm.update(states, 950);
    states.blinkRight = true;
    fsm.update(states, 1000);
    events = fsm.update(states, 1200);
    CHECK(events.size() == 1);
    CHECK(events[0].phase == npe::GesturePhase::Activated);
}

void testDwellConfirm() {
    npe::GestureTiming timing;
    timing.dwellMs = 1000;
    timing.confirmWindowMs = 500;
    timing.dwellRadius = 0.05;
    npe::DwellConfirm dwell(timing);
    const npe::ScreenPoint gaze{0.5, 0.5};

    CHECK(!dwell.update(gaze, true, false, 0));
    CHECK(!dwell.update(gaze, true, false, 500));
    CHECK(!dwell.windowOpen());
    CHECK(!dwell.update(gaze, true, false, 1000));
    CHECK(dwell.windowOpen());

    // Blink inside the window confirms.
    CHECK(dwell.update(gaze, true, true, 1200));
    CHECK(!dwell.windowOpen());

    // Without a blink the window expires.
    dwell.reset();
    dwell.update(gaze, true, false, 0);
    dwell.update(gaze, true, false, 1000);
    CHECK(dwell.windowOpen());
    CHECK(!dwell.update(gaze, true, true, 1600));
    CHECK(!dwell.windowOpen());

    // Moving out of the radius restarts the rest timer.
    dwell.reset();
    dwell.update(gaze, true, false, 0);
    dwell.update({0.7, 0.7}, true, false, 500);
    CHECK(!dwell.update(gaze, true, false, 1200));
    CHECK(!dwell.windowOpen());

    // Invalid gaze resets everything.
    dwell.update(gaze, true, false, 0);
    dwell.update(gaze, false, false, 500);
    CHECK(!dwell.update(gaze, true, false, 1500));
    CHECK(!dwell.windowOpen());
}

void testConfigParsing() {
    const std::string gesturesJson = R"({
        "thresholds": { "blinkEarRatio": 0.6, "browRaise": 0.5 },
        "timing": { "activateMs": 150, "dwellMs": 900 },
        "runtime": { "mouseMode": "eye" }
    })";
    npe::NpeConfig config = npe::parseGesturesConfig(gesturesJson);
    checkNear(config.thresholds.blinkEarRatio, 0.6);
    checkNear(config.thresholds.browRaise, 0.5);
    checkNear(config.thresholds.mouthOpenRatio, 0.35);  // default preserved
    CHECK(config.timing.activateMs == 150);
    CHECK(config.timing.dwellMs == 900);
    CHECK(config.timing.releaseMs == 250);  // default preserved
    CHECK(config.mouseMode == npe::MouseMode::Eye);

    const std::string hotkeysJson = R"({
        "bindings": [
            { "gesture": "blink_left",
              "on_activate": { "type": "key_tap", "keys": ["MEDIA_PLAY_PAUSE"] } },
            { "gesture": "mouth_open",
              "on_activate": { "type": "mouse_click", "button": "left" },
              "on_deactivate": { "type": "none" } },
            { "gesture": "smile",
              "on_activate": { "type": "mouse_move_zone", "zone": { "x": 0.5, "y": 0.1 } } }
        ]
    })";
    npe::parseHotkeysConfig(hotkeysJson, config);
    CHECK(config.bindings.size() == 3);
    npe::validateConfig(config);

    const npe::Action* play = config.findAction(npe::Gesture::BlinkLeft, npe::GesturePhase::Activated);
    CHECK(play != nullptr);
    CHECK(play->type == npe::ActionType::KeyTap);
    CHECK(play->keys.size() == 1 && play->keys[0] == "MEDIA_PLAY_PAUSE");
    CHECK(config.findAction(npe::Gesture::BlinkLeft, npe::GesturePhase::Deactivated) == nullptr);
    CHECK(config.findAction(npe::Gesture::MouthOpen, npe::GesturePhase::Activated)->button == "left");
    CHECK(config.findAction(npe::Gesture::Smile, npe::GesturePhase::Activated)->zone.x == 0.5);
    CHECK(config.findAction(npe::Gesture::Shock, npe::GesturePhase::Activated) == nullptr);

    bool threw = false;
    try {
        npe::NpeConfig bad = npe::parseGesturesConfig("{}");
        npe::parseHotkeysConfig(R"({"bindings": [{"gesture": "tongue_out",
            "on_activate": {"type": "key_tap", "keys": ["A"]}}]})", bad);
    } catch (const std::runtime_error&) {
        threw = true;
    }
    CHECK(threw);  // tongue gestures are not part of the landmark model

    threw = false;
    try {
        npe::NpeConfig bad = npe::parseGesturesConfig("{}");
        npe::parseHotkeysConfig(R"({"bindings": [{"gesture": "smile",
            "on_activate": {"type": "mouse_click", "button": "side"}}]})", bad);
        npe::validateConfig(bad);
    } catch (const std::runtime_error&) {
        threw = true;
    }
    CHECK(threw);
}

void testProfileRoundtrip() {
    npe::CalibrationProfile profile;
    profile.mapping.coefficients = {100.0, 20.0, 0.5, -15.0, 80.0, 0.25};
    profile.mapping.valid = true;
    profile.baselineEar = 0.27;
    profile.neutralMouthWidth = 1.05;
    profile.valid = true;

    const npe::CalibrationProfile parsed = npe::profileFromJson(npe::profileToJson(profile));
    CHECK(parsed.valid);
    CHECK(parsed.mapping.valid);
    for (std::size_t i = 0; i < 6; ++i) {
        checkNear(parsed.mapping.coefficients[i], profile.mapping.coefficients[i], 1e-12);
    }
    checkNear(parsed.baselineEar, 0.27, 1e-12);
    checkNear(parsed.neutralMouthWidth, 1.05, 1e-12);

    npe::MimicThresholds thresholds;
    npe::applyProfile(parsed, thresholds);
    checkNear(thresholds.baselineEar, 0.27);
    checkNear(thresholds.neutralMouthWidth, 1.05);

    const npe::CalibrationProfile empty = npe::profileFromJson("{}");
    CHECK(!empty.valid);

    bool threw = false;
    try {
        npe::profileFromJson(R"({"mapping": {"coefficients": [1, 2]}})");
    } catch (const std::runtime_error&) {
        threw = true;
    }
    CHECK(threw);
}

void testEngineGeometry() {
    const auto centered = npe::centerSquareCrop(1280, 720);
    checkNear(centered.x, 280.0);
    checkNear(centered.y, 0.0);
    checkNear(centered.width, 720.0);
    checkNear(centered.height, 720.0);

    const auto crop = npe::squareCropFromDetection(100.0, 200.0, 300.0, 400.0, 0.25);
    checkNear(crop.x, 50.0);
    checkNear(crop.y, 150.0);
    checkNear(crop.width, 300.0);
    checkNear(crop.height, 300.0);
    checkNear(npe::landmarkAxisScale(crop.width, 256, false), 300.0 / 256.0);
    checkNear(npe::landmarkAxisScale(crop.width, 256, true), 300.0);

    bool threw = false;
    try {
        npe::squareCropFromDetection(10.0, 10.0, 10.0, 20.0, 0.25);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    CHECK(threw);
}

void testSha256() {
    const std::string input = "abc";
    CHECK(npe::sha256(input.data(), input.size()) ==
          "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(npe::isSha256("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    CHECK(!npe::isSha256("abc"));
}

void testDependencyCatalog() {
    const std::filesystem::path manifest =
        std::filesystem::path(NPE_SOURCE_DIR) / "config" / "dependencies.json";
    const auto dependencies = npe::loadDependencyCatalog(manifest);
    CHECK(dependencies.size() == 7);
    const npe::Dependency* landmarks = nullptr;
    const npe::Dependency* runtime = nullptr;
    const npe::Dependency* redist = nullptr;
    for (const auto& dependency : dependencies) {
        if (dependency.id == "face-landmarks") landmarks = &dependency;
        if (dependency.id == "openvino-runtime-archive") runtime = &dependency;
        if (dependency.id == "vc-redist-x64") redist = &dependency;
        CHECK(!dependency.id.empty());
        CHECK(npe::isAllowedSourceUrl(dependency.landingPage));
        if (!dependency.artifact.url.empty()) {
            CHECK(npe::isAllowedSourceUrl(dependency.artifact.url));
            CHECK(npe::isSha256(dependency.artifact.sha256));
            CHECK(dependency.artifact.sizeBytes > 0);
        }
    }
    CHECK(landmarks != nullptr && runtime != nullptr && redist != nullptr);
    CHECK(landmarks->action == npe::InstallAction::Download);
    CHECK(landmarks->artifact.sizeBytes == 4864717);
    CHECK(landmarks->artifact.sha256 ==
          "111795f8703cdeb6d0c68a9f3cc966a0f23f8786bb00f4577a11f461fc4276ac");
    CHECK(landmarks->targetPath.filename() == "face-landmarks.onnx");
    CHECK(runtime->action == npe::InstallAction::Extract);
    CHECK(redist->action == npe::InstallAction::Installer);
    CHECK(npe::toString(npe::DependencyScope::Portable) == "portable");
    CHECK(npe::toString(npe::InstallAction::Download) == "download");
}

void testDownloadValidation() {
    CHECK(npe::isAllowedSourceUrl(
        "https://github.com/yakhyo/mediapipe-face-mesh-onnx/releases/download/weights/model.onnx"));
    CHECK(npe::isAllowedSourceUrl("https://release-assets.githubusercontent.com/model.onnx?signature=x"));
    CHECK(!npe::isAllowedSourceUrl("http://storage.openvinotoolkit.org/model.onnx"));
    CHECK(!npe::isAllowedSourceUrl("https://example.com/model.onnx"));
    CHECK(!npe::isAllowedSourceUrl("https://github.com/yakhyo/mediapipe-face-mesh-onnx/../model.onnx"));

    const npe::DownloadRequest valid{
        "https://storage.openvinotoolkit.org/model.onnx", "model.onnx",
        "111795f8703cdeb6d0c68a9f3cc966a0f23f8786bb00f4577a11f461fc4276ac", 4864717};
    npe::validateDownloadRequest(valid);
    auto rejects = [](const npe::DownloadRequest& request) {
        try {
            npe::validateDownloadRequest(request);
            return false;
        } catch (const std::runtime_error&) {
            return true;
        }
    };
    CHECK(rejects({"https://example.com/model.onnx", "model.onnx", "", 0}));
    CHECK(rejects({valid.url, "", "", 0}));
    CHECK(rejects({valid.url, "model.onnx", "invalid", 0}));
}

void testJsonRoundtrip() {
    const npe::Json root = npe::Json::parse(R"({"a": [1, 2.5, "x", true, null], "b": {"c": -3}})");
    CHECK(root.isObject());
    CHECK(root.at("a").isArray());
    CHECK(root.at("a").arrayItems().size() == 5);
    checkNear(root.at("a").arrayItems()[1].numberValue(), 2.5);
    CHECK(root.at("a").arrayItems()[2].stringValue() == "x");
    CHECK(root.at("a").arrayItems()[3].boolValue());
    CHECK(root.at("a").arrayItems()[4].isNull());
    checkNear(root.at("b").at("c").numberValue(), -3.0);
    const npe::Json reparsed = npe::Json::parse(root.dump());
    checkNear(reparsed.at("b").at("c").numberValue(), -3.0);
}

void testHeadPoseCalibrationTargets() {
    const std::vector<npe::ScreenPoint> targets = npe::headPoseCalibrationTargets(0.30);
    CHECK(targets.size() == 4);
    // Each cross sits on a diagonal, 30% away from the screen center.
    const double offset = 0.30 / std::sqrt(2.0);
    checkNear(targets[0].x, 0.5 - offset, 1e-9);
    checkNear(targets[0].y, 0.5 - offset, 1e-9);
    checkNear(targets[1].x, 0.5 + offset, 1e-9);
    checkNear(targets[1].y, 0.5 - offset, 1e-9);
    checkNear(targets[2].x, 0.5 - offset, 1e-9);
    checkNear(targets[2].y, 0.5 + offset, 1e-9);
    checkNear(targets[3].x, 0.5 + offset, 1e-9);
    checkNear(targets[3].y, 0.5 + offset, 1e-9);
    for (const npe::ScreenPoint& target : targets) {
        const double dx = target.x - 0.5;
        const double dy = target.y - 0.5;
        checkNear(std::sqrt(dx * dx + dy * dy), 0.30, 1e-9);
    }
}

void testPoseMappingBlend() {
    npe::CalibrationProfile profile;
    profile.mapping.coefficients = {1.0, 0.0, 0.0, 0.0, 1.0, 0.0};
    profile.mapping.valid = true;

    // Fallback: no pose calibrations -> base mapping.
    const npe::HeadPose somePose{0.1, 0.1, true};
    checkNear(npe::mappingForHeadPose(profile, somePose).coefficients[0], 1.0, 1e-9);

    // Two pose calibrations with distinct mappings.
    npe::PoseCalibration left;
    left.headPose = {-0.2, 0.0, true};
    left.mapping.coefficients = {2.0, 0.0, 0.0, 0.0, 1.0, 0.0};
    left.mapping.valid = true;
    npe::PoseCalibration right;
    right.headPose = {0.2, 0.0, true};
    right.mapping.coefficients = {4.0, 0.0, 0.0, 0.0, 1.0, 0.0};
    right.mapping.valid = true;
    profile.poseMappings = {left, right};

    // Exact pose match dominates the blend.
    const npe::GazeMapping atLeft = npe::mappingForHeadPose(profile, left.headPose);
    checkNear(atLeft.coefficients[0], 2.0, 0.01);
    CHECK(atLeft.coefficients[0] < 2.5);
    const npe::GazeMapping atRight = npe::mappingForHeadPose(profile, right.headPose);
    checkNear(atRight.coefficients[0], 4.0, 0.01);
    CHECK(atRight.coefficients[0] > 3.5);

    // Midpoint between both poses: symmetric weights -> exact average.
    const npe::HeadPose mid{0.0, 0.0, true};
    checkNear(npe::mappingForHeadPose(profile, mid).coefficients[0], 3.0, 1e-9);

    // Invalid pose falls back to the base mapping.
    const npe::HeadPose invalidPose;
    checkNear(npe::mappingForHeadPose(profile, invalidPose).coefficients[0], 1.0, 1e-9);
}

}  // namespace

int main() {
    const std::vector<std::pair<const char*, void (*)()>> tests = {
        {"neutral metrics", testNeutralMetrics},
        {"blink detection", testBlinkDetection},
        {"mouth open", testMouthOpen},
        {"smile", testSmile},
        {"unilateral mouth corner", testUnilateralMouthCorner},
        {"eyebrows and shock", testEyebrowsAndShock},
        {"gaze estimation", testGazeEstimation},
        {"calibration recovery", testCalibrationRecovery},
        {"calibration residuals and failure", testCalibrationResidualsAndFailure},
        {"head pose calibration targets", testHeadPoseCalibrationTargets},
        {"pose mapping blend", testPoseMappingBlend},
        {"filters", testFilters},
        {"gesture state machine", testGestureStateMachine},
        {"dwell confirm", testDwellConfirm},
        {"config parsing", testConfigParsing},
        {"profile roundtrip", testProfileRoundtrip},
        {"engine geometry", testEngineGeometry},
        {"sha256", testSha256},
        {"dependency catalog", testDependencyCatalog},
        {"download validation", testDownloadValidation},
        {"json roundtrip", testJsonRoundtrip},
    };
    int failures = 0;
    for (const auto& [name, test] : tests) {
        try {
            test();
            std::cout << "PASS: " << name << '\n';
        } catch (const std::exception& error) {
            ++failures;
            std::cout << "FAIL: " << name << ": " << error.what() << '\n';
        }
    }
    std::cout << (tests.size() - failures) << "/" << tests.size() << " tests passed\n";
    return failures == 0 ? 0 : 1;
}
