// What rec.cpp gives the other units. Read through mod.h, which brings the headers in their order.
#ifndef MW4VR_REC_H
#define MW4VR_REC_H

extern void *volatile g_recDev; // the video's own device (shares the vtable with the game's, like the VR runtime's)
// the hot key (Ctrl+F5); once a frame, on the render thread
void recKeys();
// a video runs: the frame's layers are wanted whether the headset shows them or not
bool recRunning();
// once at the beginning of a Present's work for the headset: is this frame's picture one for the video?
bool recBegin();
// while recBegin said yes: what was put into the swap chain's image in this frame. keep: tex itself lasts until
// recFrame (a reference is held); otherwise a copy is made now.
void recImage(XrSwapchain sc, ID3D11DeviceContext *ctx, ID3D11Texture2D *tex, bool keep);
// this swap chain is about to be destroyed: what was kept of it goes, its place is free for another
void recForget(XrSwapchain sc);
// while recBegin said yes: this frame's flat screen (a menu, a film) lies in a swap chain of its own, not in the
// eyes' (mw4hook's interface, vr.cpp) - it fills the video's picture as the eyes' would
void recScreen(XrSwapchain sc);
// the frame's layers as they go to xrEndFrame: drawn for both eyes, side by side, into the video's next picture
void recFrame(ID3D11DeviceContext *ctx, const XrCompositionLayerBaseHeader *const *layers, uint32_t n);
// while a video runs: a red light into the HUD layer's image (w x h used of it) - in the headset, not in the video
void recLight(ID3D11DeviceContext *ctx, ID3D11Texture2D *tex, UINT w, UINT h);
void recExitHook(); // from now on a video or a measuring run is ended in good order when the game ends

#endif // MW4VR_REC_H

// [vr] layers_in_eyes=1 (a headset on its own, whose runtime shows one screen beside the eyes' pictures and no more):
// the screens of a frame are drawn into the eyes' pictures here, as the video does it, and not handed to the runtime.
// g_recMerge: on - a swap chain's picture is remembered whether a video runs or not.
// recCompose: every quad of layers into eye[0] and eye[1] (the images of proj's views, still held). false: not done
// empty: the eyes' pictures hold nothing yet - they are made black first
extern bool g_recMerge;
bool recCompose(ID3D11DeviceContext *ctx, const XrCompositionLayerBaseHeader *const *layers, uint32_t n,
                const XrCompositionLayerProjection *proj, ID3D11Texture2D *const *eye, bool empty = false);
