// What water.cpp gives the other units. Read through mod.h, which brings the headers in their order.
#ifndef MW4VR_WATER_H
#define MW4VR_WATER_H

// a device was made: the renderer's water shader is replaced as it makes it ([vr] water_plain=1; else nothing)
void waterHook(ID3D11Device *dev);

#endif // MW4VR_WATER_H
