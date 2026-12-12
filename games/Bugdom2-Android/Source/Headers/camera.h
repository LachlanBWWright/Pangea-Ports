//
// camera.h
//


void InitCamera_Terrain(void);
void InitCamera_Tunnel(void);

void UpdateCamera(void);
#if !defined(__EMSCRIPTEN__) && !defined(__ANDROID__)
void DisposeLensFlareDepthProbe(void);
#endif

void PrepAnaglyphCameras(void);
void RestoreCamerasFromAnaglyph(void);
void CalcAnaglyphCameraOffset(short pass);
