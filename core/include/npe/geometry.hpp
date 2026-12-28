#pragma once

namespace npe {

struct CropRegion {
    double x = 0.0;
    double y = 0.0;
    double width = 0.0;
    double height = 0.0;
};

CropRegion centerSquareCrop(int frameWidth, int frameHeight);
CropRegion squareCropFromDetection(double x0, double y0, double x1, double y1,
                                   double margin);
double landmarkAxisScale(double cropSize, int inputSize, bool normalized);

}
