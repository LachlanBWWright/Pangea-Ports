#pragma once
#include <stdbool.h>
bool Sandbox_SetListener(int slot,const float position[3],const float forward[3],const float up[3],bool enabled);
void Sandbox_SpatialGains(const float position[3],float minimum,float maximum,float* left,float* right);
void Sandbox_ClearListeners(void);
