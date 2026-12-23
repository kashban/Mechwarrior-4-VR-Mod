// ---------------------------------------------------------------------------------------------
// The game's sound outlives its audio device ([vr] sound_keep=1, as the mod comes).
//
// The game opens the audio device by its GUID and takes any error DirectSound tells later for a fatal one: it ends.
// With Virtual Desktop that device is the headset's, and it goes when the headset has slept for some minutes - the
// game was gone with it. DirectSound itself does not get over it either: every buffer, the default device's too,
// answers DSERR_BUFFERLOST from then on, no new one can be made, and the device's return changes nothing.
//
// So the game gets objects of the mod's in front of DirectSound's. They keep what the game set - each sound's data,
// its volume and place, where it plays - and pass everything on. When the device is lost, DirectSound's objects are
// given back and the game is told that all is well: a sound "plays on" by the clock, a lock gives the kept data. Once
// Windows has a device again all of them are made anew there, and what played goes on where it would be by now.
//
// Where the game plays on Windows' default device (it takes the first one listed) the sound also goes along when that
// changes: back into the headset when it is there again.
//
// [debug] sound_drop=N: for a test, every N seconds as if the device was lost, for five seconds.

#include "mod.h"
#include <mmreg.h>
#include <dsound.h>
#include <memory>
#include <unordered_map>

typedef HRESULT(WINAPI *SndPFN_Create)(LPCGUID, LPDIRECTSOUND *, LPUNKNOWN);
typedef HRESULT(WINAPI *SndPFN_DeviceID)(LPCGUID, LPGUID);
static SndPFN_Create g_sndCreate;
static SndPFN_DeviceID g_sndDeviceID;
static std::recursive_mutex g_sndMx; // the game's threads, one at a time; also over what follows

// (the system's header only declares them; dxguid.lib is not linked)
static const GUID SND_IID_DS = {0x279AFA83, 0x4981, 0x11CE, {0xA5, 0x21, 0x00, 0x20, 0xAF, 0x0B, 0xE5, 0x60}};
static const GUID SND_IID_LISTENER = {0x279AFA84, 0x4981, 0x11CE, {0xA5, 0x21, 0x00, 0x20, 0xAF, 0x0B, 0xE5, 0x60}};
static const GUID SND_IID_BUFFER = {0x279AFA85, 0x4981, 0x11CE, {0xA5, 0x21, 0x00, 0x20, 0xAF, 0x0B, 0xE5, 0x60}};
static const GUID SND_IID_3D = {0x279AFA86, 0x4981, 0x11CE, {0xA5, 0x21, 0x00, 0x20, 0xAF, 0x0B, 0xE5, 0x60}};
static const GUID SND_DEFAULT = {0xDEF00000, 0x9C6D, 0x47ED, {0xAA, 0xF1, 0x4D, 0xDA, 0x8F, 0x2B, 0x5C, 0x03}};

enum : DWORD { SND_RETRY_MS = 1000, SND_DROP_MS = 5000 };

struct SndDevice;
struct SndBuffer;

static bool sndGone(HRESULT r) {
    return r == DSERR_BUFFERLOST || r == DSERR_NODRIVER || r == (HRESULT)0x88890004 /* AUDCLNT_E_DEVICE_INVALIDATED */ ||
           r == (HRESULT)0x88890026 /* AUDCLNT_E_RESOURCES_INVALIDATED */;
}

// a sound's data: shared by a buffer and those duplicated from it, as DirectSound shares it
struct SndData {
    std::vector<BYTE> bytes;
};

struct SndBuffer3D final : IDirectSound3DBuffer {
    SndBuffer *b = nullptr;
    IDirectSound3DBuffer *real = nullptr;
    DS3DBUFFER p = {};
    HRESULT put(HRESULT r);
    STDMETHODIMP QueryInterface(REFIID, void **) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;
    STDMETHODIMP GetAllParameters(LPDS3DBUFFER) override;
    STDMETHODIMP GetConeAngles(LPDWORD, LPDWORD) override;
    STDMETHODIMP GetConeOrientation(D3DVECTOR *) override;
    STDMETHODIMP GetConeOutsideVolume(LPLONG) override;
    STDMETHODIMP GetMaxDistance(D3DVALUE *) override;
    STDMETHODIMP GetMinDistance(D3DVALUE *) override;
    STDMETHODIMP GetMode(LPDWORD) override;
    STDMETHODIMP GetPosition(D3DVECTOR *) override;
    STDMETHODIMP GetVelocity(D3DVECTOR *) override;
    STDMETHODIMP SetAllParameters(LPCDS3DBUFFER, DWORD) override;
    STDMETHODIMP SetConeAngles(DWORD, DWORD, DWORD) override;
    STDMETHODIMP SetConeOrientation(D3DVALUE, D3DVALUE, D3DVALUE, DWORD) override;
    STDMETHODIMP SetConeOutsideVolume(LONG, DWORD) override;
    STDMETHODIMP SetMaxDistance(D3DVALUE, DWORD) override;
    STDMETHODIMP SetMinDistance(D3DVALUE, DWORD) override;
    STDMETHODIMP SetMode(DWORD, DWORD) override;
    STDMETHODIMP SetPosition(D3DVALUE, D3DVALUE, D3DVALUE, DWORD) override;
    STDMETHODIMP SetVelocity(D3DVALUE, D3DVALUE, D3DVALUE, DWORD) override;
};

struct SndListener final : IDirectSound3DListener {
    SndBuffer *b = nullptr;
    IDirectSound3DListener *real = nullptr;
    DS3DLISTENER p = {};
    HRESULT put(HRESULT r);
    STDMETHODIMP QueryInterface(REFIID, void **) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;
    STDMETHODIMP GetAllParameters(LPDS3DLISTENER) override;
    STDMETHODIMP GetDistanceFactor(D3DVALUE *) override;
    STDMETHODIMP GetDopplerFactor(D3DVALUE *) override;
    STDMETHODIMP GetOrientation(D3DVECTOR *, D3DVECTOR *) override;
    STDMETHODIMP GetPosition(D3DVECTOR *) override;
    STDMETHODIMP GetRolloffFactor(D3DVALUE *) override;
    STDMETHODIMP GetVelocity(D3DVECTOR *) override;
    STDMETHODIMP SetAllParameters(LPCDS3DLISTENER, DWORD) override;
    STDMETHODIMP SetDistanceFactor(D3DVALUE, DWORD) override;
    STDMETHODIMP SetDopplerFactor(D3DVALUE, DWORD) override;
    STDMETHODIMP SetOrientation(D3DVALUE, D3DVALUE, D3DVALUE, D3DVALUE, D3DVALUE, D3DVALUE, DWORD) override;
    STDMETHODIMP SetPosition(D3DVALUE, D3DVALUE, D3DVALUE, DWORD) override;
    STDMETHODIMP SetRolloffFactor(D3DVALUE, DWORD) override;
    STDMETHODIMP SetVelocity(D3DVALUE, D3DVALUE, D3DVALUE, DWORD) override;
    STDMETHODIMP CommitDeferredSettings() override;
};

struct SndBuffer final : IDirectSoundBuffer {
    ULONG refs = 1;
    SndDevice *dev;
    IDirectSoundBuffer *real = nullptr;
    DSBUFFERDESC desc = {};
    std::vector<BYTE> format; // a WAVEFORMATEX with what follows it
    std::shared_ptr<SndData> data;
    DSBCAPS caps = {};
    LONG volume = 0, pan = 0;
    DWORD frequency = 0; // 0: the format's own
    bool playing = false, shadow = false; // shadow: the game holds a lock on the kept data
    BYTE *start = nullptr; // where the real buffer's data begins (known from the first lock on)
    DWORD flags = 0, priority = 0;
    DWORD at = 0;       // where it played ...
    LONGLONG since = 0; // ... at this time (perfNow)
    SndBuffer3D three;
    SndListener ear;
    bool hasThree = false, hasEar = false;
    // one the game had before the mod came: its own pointers, which stay the game's (never released here)
    IDirectSoundBuffer *old = nullptr;
    IDirectSound3DBuffer *oldThree = nullptr;

    explicit SndBuffer(SndDevice *d);
    ~SndBuffer();
    bool primary() const { return (desc.dwFlags & DSBCAPS_PRIMARYBUFFER) != 0; }
    const WAVEFORMATEX *wf() const { return format.empty() ? nullptr : (const WAVEFORMATEX *)format.data(); }
    void take(IDirectSoundBuffer *r);  // the real one, just made: what the mod has to know of it
    void drop();                       // ... given back
    HRESULT again(IDirectSound *ds);   // ... and made anew
    void setFormat(const WAVEFORMATEX *f);
    void clock();                      // at and since brought to now; a sound that is through stops
    bool ok(HRESULT r);                // false: the device is gone (and dropped)
    IUnknown *query(REFIID id);

    STDMETHODIMP QueryInterface(REFIID, void **) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;
    STDMETHODIMP GetCaps(LPDSBCAPS) override;
    STDMETHODIMP GetCurrentPosition(LPDWORD, LPDWORD) override;
    STDMETHODIMP GetFormat(LPWAVEFORMATEX, DWORD, LPDWORD) override;
    STDMETHODIMP GetVolume(LPLONG) override;
    STDMETHODIMP GetPan(LPLONG) override;
    STDMETHODIMP GetFrequency(LPDWORD) override;
    STDMETHODIMP GetStatus(LPDWORD) override;
    STDMETHODIMP Initialize(LPDIRECTSOUND, LPCDSBUFFERDESC) override { return DSERR_ALREADYINITIALIZED; }
    STDMETHODIMP Lock(DWORD, DWORD, LPVOID *, LPDWORD, LPVOID *, LPDWORD, DWORD) override;
    STDMETHODIMP Play(DWORD, DWORD, DWORD) override;
    STDMETHODIMP SetCurrentPosition(DWORD) override;
    STDMETHODIMP SetFormat(LPCWAVEFORMATEX) override;
    STDMETHODIMP SetVolume(LONG) override;
    STDMETHODIMP SetPan(LONG) override;
    STDMETHODIMP SetFrequency(DWORD) override;
    STDMETHODIMP Stop() override;
    STDMETHODIMP Unlock(LPVOID, DWORD, LPVOID, DWORD) override;
    STDMETHODIMP Restore() override;
};

struct SndDevice final : IDirectSound {
    ULONG refs = 1;
    IDirectSound *real = nullptr;
    IDirectSound *first = nullptr; // the one the game opened before the mod came: kept, its buffers go on as names
    bool lost = false;             // it was lost at least once
    GUID guid = {};      // the device it was opened on
    bool follow = false; // that was Windows' default device: the sound goes along when another becomes it
    HWND hwnd = nullptr;
    DWORD level = 0, speakers = 0;
    DSCAPS caps = {};
    DWORD tryAt = 0;
    std::vector<SndBuffer *> all;

    void lose(const char *why, HRESULT r, DWORD wait = SND_RETRY_MS);
    void revive();
    STDMETHODIMP QueryInterface(REFIID, void **) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;
    STDMETHODIMP CreateSoundBuffer(LPCDSBUFFERDESC, LPDIRECTSOUNDBUFFER *, LPUNKNOWN) override;
    STDMETHODIMP GetCaps(LPDSCAPS) override;
    STDMETHODIMP DuplicateSoundBuffer(LPDIRECTSOUNDBUFFER, LPDIRECTSOUNDBUFFER *) override;
    STDMETHODIMP SetCooperativeLevel(HWND, DWORD) override;
    STDMETHODIMP Compact() override { return DS_OK; }
    STDMETHODIMP GetSpeakerConfig(LPDWORD) override;
    STDMETHODIMP SetSpeakerConfig(DWORD) override;
    STDMETHODIMP Initialize(LPCGUID) override { return DSERR_ALREADYINITIALIZED; }
};
static std::vector<SndDevice *> g_sndDevices;
static SndBuffer *sndOldBuffer(IDirectSoundBuffer *b);

// the lock, and how deep in the mod's own code its owner is: calls from there are DirectSound's own (see SndVia)
static int g_sndDepth;
struct SndGuard {
    SndGuard() { g_sndMx.lock(), ++g_sndDepth; }
    ~SndGuard() { --g_sndDepth, g_sndMx.unlock(); }
    SndGuard(const SndGuard &) = delete;
    SndGuard &operator=(const SndGuard &) = delete;
};
#define SND_LOCK SndGuard sndLock
template <class T> static void sndFree(T *&p) {
    if (p) p->Release();
    p = nullptr;
}

// ---- a buffer ----
SndBuffer::SndBuffer(SndDevice *d) : dev(d) {
    three.b = ear.b = this;
    dev->AddRef();
    dev->all.push_back(this);
}
SndBuffer::~SndBuffer() {
    drop();
    dev->all.erase(std::remove(dev->all.begin(), dev->all.end(), this), dev->all.end());
    dev->Release();
}
void SndBuffer::drop() {
    if (three.real == oldThree) three.real = nullptr;
    if (real == old) real = nullptr;
    sndFree(three.real);
    sndFree(ear.real);
    sndFree(real);
    start = nullptr;
}
void SndBuffer::setFormat(const WAVEFORMATEX *f) {
    if (!f) return;
    // (a plain PCM format may be handed over without its last member, cbSize)
    const size_t n = f->wFormatTag == WAVE_FORMAT_PCM ? sizeof(PCMWAVEFORMAT) : sizeof(WAVEFORMATEX) + f->cbSize;
    format.assign((std::max)(n, sizeof(WAVEFORMATEX)), 0);
    memcpy(format.data(), f, n);
}
void SndBuffer::take(IDirectSoundBuffer *r) {
    real = r;
    caps.dwSize = sizeof caps;
    real->GetCaps(&caps);
    if (hasThree) real->QueryInterface(SND_IID_3D, (void **)&three.real);
    if (hasEar) real->QueryInterface(SND_IID_LISTENER, (void **)&ear.real);
}
bool SndBuffer::ok(HRESULT r) {
    if (!sndGone(r)) return true;
    dev->lose("the audio device is gone", r);
    return false;
}
void SndBuffer::clock() {
    const LONGLONG now = perfNow();
    if (playing && !primary() && wf() && data) {
        const DWORD rate = (frequency ? frequency : wf()->nSamplesPerSec) * wf()->nBlockAlign;
        bool ended = false;
        at = mcSoundAt(at, (double)(now - since) * 1000 / perfFreq(), rate, (uint32_t)data->bytes.size(), wf()->nBlockAlign,
                       (flags & DSBPLAY_LOOPING) != 0, &ended);
        if (ended) playing = false;
    }
    since = now;
}
HRESULT SndBuffer::again(IDirectSound *ds) {
    IDirectSoundBuffer *r = nullptr;
    HRESULT hr = DSERR_INVALIDPARAM;
    if (primary()) {
        hr = ds->CreateSoundBuffer(&desc, &r, nullptr);
        if (SUCCEEDED(hr) && wf()) r->SetFormat(wf());
    } else {
        // one of the same data is there already: duplicated from it, so that they share it again
        for (SndBuffer *o : dev->all)
            if (o != this && o->real && o->data == data) {
                hr = ds->DuplicateSoundBuffer(o->real, &r);
                break;
            }
        if (FAILED(hr)) {
            DSBUFFERDESC d = desc;
            d.lpwfxFormat = (LPWAVEFORMATEX)wf();
            hr = ds->CreateSoundBuffer(&d, &r, nullptr);
            void *p = nullptr;
            DWORD n = 0;
            if (SUCCEEDED(hr)) hr = r->Lock(0, 0, &p, &n, nullptr, nullptr, DSBLOCK_ENTIREBUFFER);
            if (SUCCEEDED(hr)) {
                memcpy(p, data->bytes.data(), (std::min)((size_t)n, data->bytes.size()));
                hr = r->Unlock(p, n, nullptr, 0);
            }
        }
    }
    if (FAILED(hr)) {
        sndFree(r);
        return hr;
    }
    take(r);
    if (caps.dwFlags & DSBCAPS_CTRLVOLUME) real->SetVolume(volume);
    if (caps.dwFlags & DSBCAPS_CTRLPAN) real->SetPan(pan);
    if (frequency && (caps.dwFlags & DSBCAPS_CTRLFREQUENCY)) real->SetFrequency(frequency);
    if (three.real) three.real->SetAllParameters(&three.p, DS3D_IMMEDIATE);
    if (ear.real) ear.real->SetAllParameters(&ear.p, DS3D_IMMEDIATE);
    clock();
    if (!primary()) real->SetCurrentPosition(at);
    return playing ? real->Play(0, priority, flags) : DS_OK;
}
IUnknown *SndBuffer::query(REFIID id) {
    if (id == __uuidof(IUnknown) || id == SND_IID_BUFFER) return this;
    if (id == SND_IID_3D) {
        if (!hasThree && real && SUCCEEDED(real->QueryInterface(id, (void **)&three.real))) {
            hasThree = true;
            three.p.dwSize = sizeof three.p;
            three.real->GetAllParameters(&three.p);
        }
        // made while there was no device: DirectSound's own values
        if (!hasThree && !real && (desc.dwFlags & DSBCAPS_CTRL3D) && !primary()) {
            hasThree = true;
            three.p = {sizeof three.p, {}, {}, 360, 360, {0, 0, 1}, 0, 1.0f, 1e9f, DS3DMODE_NORMAL};
        }
        return hasThree ? &three : nullptr;
    }
    if (id == SND_IID_LISTENER) {
        if (!hasEar && real && SUCCEEDED(real->QueryInterface(id, (void **)&ear.real))) {
            hasEar = true;
            ear.p.dwSize = sizeof ear.p;
            ear.real->GetAllParameters(&ear.p);
        }
        if (!hasEar && !real && (desc.dwFlags & DSBCAPS_CTRL3D) && primary()) {
            hasEar = true;
            ear.p = {sizeof ear.p, {}, {}, {0, 0, 1}, {0, 1, 0}, 1, 1, 1};
        }
        return hasEar ? &ear : nullptr;
    }
    return nullptr;
}
STDMETHODIMP SndBuffer::QueryInterface(REFIID id, void **out) {
    if (!out) return E_POINTER;
    SND_LOCK;
    *out = query(id);
    if (*out) return AddRef(), S_OK;
    // (anything else, the effects of old sound cards among it, is DirectSound's own answer)
    return real ? real->QueryInterface(id, out) : E_NOINTERFACE;
}
ULONG STDMETHODCALLTYPE SndBuffer::AddRef() {
    SND_LOCK;
    return ++refs;
}
ULONG STDMETHODCALLTYPE SndBuffer::Release() {
    SND_LOCK;
    const ULONG n = --refs;
    if (!n) delete this;
    return n;
}
STDMETHODIMP SndBuffer::GetCaps(LPDSBCAPS c) {
    SND_LOCK;
    if (!c || c->dwSize < sizeof *c) return DSERR_INVALIDPARAM;
    if (real) return real->GetCaps(c);
    *c = caps;
    return DS_OK;
}
STDMETHODIMP SndBuffer::GetCurrentPosition(LPDWORD play, LPDWORD write) {
    SND_LOCK;
    if (real) {
        DWORD p = 0, w = 0;
        const HRESULT r = real->GetCurrentPosition(&p, &w);
        if (ok(r)) {
            if (SUCCEEDED(r)) at = p, since = perfNow();
            if (play) *play = p;
            if (write) *write = w;
            return r;
        }
    }
    clock();
    if (play) *play = at;
    if (write) *write = at;
    return DS_OK;
}
STDMETHODIMP SndBuffer::GetFormat(LPWAVEFORMATEX f, DWORD size, LPDWORD written) {
    SND_LOCK;
    if (real) {
        const HRESULT r = real->GetFormat(f, size, written);
        if (ok(r)) return r;
    }
    const DWORD n = (DWORD)(std::min)((size_t)size, format.size());
    if (f && n) memcpy(f, format.data(), n);
    if (written) *written = f ? n : (DWORD)format.size();
    return DS_OK;
}
STDMETHODIMP SndBuffer::GetVolume(LPLONG v) {
    SND_LOCK;
    if (real) return real->GetVolume(v);
    if (v) *v = volume;
    return v ? DS_OK : DSERR_INVALIDPARAM;
}
STDMETHODIMP SndBuffer::GetPan(LPLONG v) {
    SND_LOCK;
    if (real) return real->GetPan(v);
    if (v) *v = pan;
    return v ? DS_OK : DSERR_INVALIDPARAM;
}
STDMETHODIMP SndBuffer::GetFrequency(LPDWORD v) {
    SND_LOCK;
    if (real) return real->GetFrequency(v);
    if (v) *v = frequency ? frequency : wf() ? wf()->nSamplesPerSec : 0;
    return v ? DS_OK : DSERR_INVALIDPARAM;
}
STDMETHODIMP SndBuffer::GetStatus(LPDWORD s) {
    SND_LOCK;
    if (!s) return DSERR_INVALIDPARAM;
    if (real) {
        const HRESULT r = real->GetStatus(s);
        // (a lost buffer may be told by its status alone)
        if (ok(SUCCEEDED(r) && (*s & DSBSTATUS_BUFFERLOST) ? DSERR_BUFFERLOST : r)) {
            if (SUCCEEDED(r)) playing = (*s & DSBSTATUS_PLAYING) != 0;
            return r;
        }
    }
    clock();
    *s = playing ? DSBSTATUS_PLAYING | (flags & DSBPLAY_LOOPING ? DSBSTATUS_LOOPING : 0) : 0;
    return DS_OK;
}
STDMETHODIMP SndBuffer::Lock(DWORD from, DWORD n, LPVOID *p1, LPDWORD n1, LPVOID *p2, LPDWORD n2, DWORD how) {
    SND_LOCK;
    if (real) {
        const HRESULT r = real->Lock(from, n, p1, n1, p2, n2, how);
        if (SUCCEEDED(r) && p1 && !(how & DSBLOCK_FROMWRITECURSOR))
            start = (BYTE *)*p1 - (how & DSBLOCK_ENTIREBUFFER ? 0 : from);
        if (ok(r)) return r;
    }
    if (!data || data->bytes.empty() || !p1 || !n1) return DSERR_INVALIDPARAM;
    const DWORD size = (DWORD)data->bytes.size();
    clock();
    if (how & DSBLOCK_FROMWRITECURSOR) from = at;
    if (how & DSBLOCK_ENTIREBUFFER) n = size;
    if (from >= size || n > size) return DSERR_INVALIDPARAM;
    *p1 = data->bytes.data() + from;
    *n1 = (std::min)(n, size - from);
    if (p2) *p2 = n > *n1 ? data->bytes.data() : nullptr;
    if (n2) *n2 = p2 ? n - *n1 : 0;
    shadow = true;
    return DS_OK;
}
STDMETHODIMP SndBuffer::Unlock(LPVOID p1, DWORD n1, LPVOID p2, DWORD n2) {
    SND_LOCK;
    if (shadow) { // the kept data was written itself; a real buffer made meanwhile gets it
        shadow = false;
        void *p = nullptr;
        DWORD n = 0;
        if (real && SUCCEEDED(real->Lock(0, 0, &p, &n, nullptr, nullptr, DSBLOCK_ENTIREBUFFER))) {
            memcpy(p, data->bytes.data(), (std::min)((size_t)n, data->bytes.size()));
            real->Unlock(p, n, nullptr, 0);
        }
        return DS_OK;
    }
    // (lost while the game wrote: what it wrote went with the buffer)
    if (!real) return DS_OK;
    if (data && p1 && n1) {
        const size_t size = data->bytes.size(), off = (size_t)((BYTE *)p1 - start);
        if (start && off < size && n1 <= size - off) memcpy(data->bytes.data() + off, p1, n1);
        if (p2 && n2 && n2 <= size) memcpy(data->bytes.data(), p2, n2);
    }
    const HRESULT r = real->Unlock(p1, n1, p2, n2);
    return ok(r) ? r : DS_OK;
}
STDMETHODIMP SndBuffer::Play(DWORD, DWORD prio, DWORD how) {
    SND_LOCK;
    clock();
    playing = true, priority = prio, flags = how;
    if (real) {
        const HRESULT r = real->Play(0, prio, how);
        if (ok(r)) {
            if (FAILED(r)) playing = false;
            return r;
        }
    }
    return DS_OK;
}
STDMETHODIMP SndBuffer::SetCurrentPosition(DWORD p) {
    SND_LOCK;
    if (real) {
        const HRESULT r = real->SetCurrentPosition(p);
        if (ok(r) && FAILED(r)) return r;
    }
    at = p, since = perfNow();
    return DS_OK;
}
STDMETHODIMP SndBuffer::SetFormat(LPCWAVEFORMATEX f) {
    SND_LOCK;
    if (!f) return DSERR_INVALIDPARAM;
    if (real) {
        const HRESULT r = real->SetFormat(f);
        if (ok(r) && FAILED(r)) return r;
    }
    setFormat(f);
    return DS_OK;
}
STDMETHODIMP SndBuffer::SetVolume(LONG v) {
    SND_LOCK;
    if (real) {
        const HRESULT r = real->SetVolume(v);
        if (ok(r) && FAILED(r)) return r;
    }
    volume = v;
    return DS_OK;
}
STDMETHODIMP SndBuffer::SetPan(LONG v) {
    SND_LOCK;
    if (real) {
        const HRESULT r = real->SetPan(v);
        if (ok(r) && FAILED(r)) return r;
    }
    pan = v;
    return DS_OK;
}
STDMETHODIMP SndBuffer::SetFrequency(DWORD v) {
    SND_LOCK;
    if (real) {
        const HRESULT r = real->SetFrequency(v);
        if (ok(r) && FAILED(r)) return r;
    }
    clock(); // (up to now it played at the old rate)
    frequency = v;
    return DS_OK;
}
STDMETHODIMP SndBuffer::Stop() {
    SND_LOCK;
    clock();
    playing = false;
    if (real) {
        const HRESULT r = real->Stop();
        if (ok(r)) return r;
    }
    return DS_OK;
}
STDMETHODIMP SndBuffer::Restore() {
    SND_LOCK;
    if (real) {
        const HRESULT r = real->Restore();
        if (ok(r)) return r;
    }
    return DS_OK;
}

// ---- a buffer's place ----
HRESULT SndBuffer3D::put(HRESULT r) { return b->ok(r) ? r : DS_OK; }
STDMETHODIMP SndBuffer3D::QueryInterface(REFIID id, void **out) { return b->QueryInterface(id, out); }
ULONG STDMETHODCALLTYPE SndBuffer3D::AddRef() { return b->AddRef(); }
ULONG STDMETHODCALLTYPE SndBuffer3D::Release() { return b->Release(); }
STDMETHODIMP SndBuffer3D::GetAllParameters(LPDS3DBUFFER o) {
    SND_LOCK;
    if (!o || o->dwSize < sizeof *o) return DSERR_INVALIDPARAM;
    *o = p;
    return DS_OK;
}
// one value read from what is kept
#define SND_GET(cls, name, type, member)                                                                               \
    STDMETHODIMP cls::name(type *o) {                                                                                  \
        SND_LOCK;                                                                                                      \
        if (!o) return DSERR_INVALIDPARAM;                                                                             \
        *o = p.member;                                                                                                 \
        return DS_OK;                                                                                                  \
    }
SND_GET(SndBuffer3D, GetConeOrientation, D3DVECTOR, vConeOrientation)
SND_GET(SndBuffer3D, GetConeOutsideVolume, LONG, lConeOutsideVolume)
SND_GET(SndBuffer3D, GetMaxDistance, D3DVALUE, flMaxDistance)
SND_GET(SndBuffer3D, GetMinDistance, D3DVALUE, flMinDistance)
SND_GET(SndBuffer3D, GetMode, DWORD, dwMode)
SND_GET(SndBuffer3D, GetPosition, D3DVECTOR, vPosition)
SND_GET(SndBuffer3D, GetVelocity, D3DVECTOR, vVelocity)
STDMETHODIMP SndBuffer3D::GetConeAngles(LPDWORD in, LPDWORD out) {
    SND_LOCK;
    if (!in || !out) return DSERR_INVALIDPARAM;
    *in = p.dwInsideConeAngle, *out = p.dwOutsideConeAngle;
    return DS_OK;
}
STDMETHODIMP SndBuffer3D::SetAllParameters(LPCDS3DBUFFER v, DWORD how) {
    SND_LOCK;
    if (!v || v->dwSize < sizeof *v) return DSERR_INVALIDPARAM;
    p = *v;
    p.dwSize = sizeof p;
    return real ? put(real->SetAllParameters(v, how)) : DS_OK;
}
STDMETHODIMP SndBuffer3D::SetConeAngles(DWORD in, DWORD out, DWORD how) {
    SND_LOCK;
    p.dwInsideConeAngle = in, p.dwOutsideConeAngle = out;
    return real ? put(real->SetConeAngles(in, out, how)) : DS_OK;
}
STDMETHODIMP SndBuffer3D::SetConeOrientation(D3DVALUE x, D3DVALUE y, D3DVALUE z, DWORD how) {
    SND_LOCK;
    p.vConeOrientation = {x, y, z};
    return real ? put(real->SetConeOrientation(x, y, z, how)) : DS_OK;
}
STDMETHODIMP SndBuffer3D::SetConeOutsideVolume(LONG v, DWORD how) {
    SND_LOCK;
    p.lConeOutsideVolume = v;
    return real ? put(real->SetConeOutsideVolume(v, how)) : DS_OK;
}
STDMETHODIMP SndBuffer3D::SetMaxDistance(D3DVALUE v, DWORD how) {
    SND_LOCK;
    p.flMaxDistance = v;
    return real ? put(real->SetMaxDistance(v, how)) : DS_OK;
}
STDMETHODIMP SndBuffer3D::SetMinDistance(D3DVALUE v, DWORD how) {
    SND_LOCK;
    p.flMinDistance = v;
    return real ? put(real->SetMinDistance(v, how)) : DS_OK;
}
STDMETHODIMP SndBuffer3D::SetMode(DWORD v, DWORD how) {
    SND_LOCK;
    p.dwMode = v;
    return real ? put(real->SetMode(v, how)) : DS_OK;
}
STDMETHODIMP SndBuffer3D::SetPosition(D3DVALUE x, D3DVALUE y, D3DVALUE z, DWORD how) {
    SND_LOCK;
    p.vPosition = {x, y, z};
    return real ? put(real->SetPosition(x, y, z, how)) : DS_OK;
}
STDMETHODIMP SndBuffer3D::SetVelocity(D3DVALUE x, D3DVALUE y, D3DVALUE z, DWORD how) {
    SND_LOCK;
    p.vVelocity = {x, y, z};
    return real ? put(real->SetVelocity(x, y, z, how)) : DS_OK;
}

// ---- the listener ----
HRESULT SndListener::put(HRESULT r) { return b->ok(r) ? r : DS_OK; }
STDMETHODIMP SndListener::QueryInterface(REFIID id, void **out) { return b->QueryInterface(id, out); }
ULONG STDMETHODCALLTYPE SndListener::AddRef() { return b->AddRef(); }
ULONG STDMETHODCALLTYPE SndListener::Release() { return b->Release(); }
STDMETHODIMP SndListener::GetAllParameters(LPDS3DLISTENER o) {
    SND_LOCK;
    if (!o || o->dwSize < sizeof *o) return DSERR_INVALIDPARAM;
    *o = p;
    return DS_OK;
}
SND_GET(SndListener, GetDistanceFactor, D3DVALUE, flDistanceFactor)
SND_GET(SndListener, GetDopplerFactor, D3DVALUE, flDopplerFactor)
SND_GET(SndListener, GetPosition, D3DVECTOR, vPosition)
SND_GET(SndListener, GetRolloffFactor, D3DVALUE, flRolloffFactor)
SND_GET(SndListener, GetVelocity, D3DVECTOR, vVelocity)
STDMETHODIMP SndListener::GetOrientation(D3DVECTOR *front, D3DVECTOR *top) {
    SND_LOCK;
    if (!front || !top) return DSERR_INVALIDPARAM;
    *front = p.vOrientFront, *top = p.vOrientTop;
    return DS_OK;
}
STDMETHODIMP SndListener::SetAllParameters(LPCDS3DLISTENER v, DWORD how) {
    SND_LOCK;
    if (!v || v->dwSize < sizeof *v) return DSERR_INVALIDPARAM;
    p = *v;
    p.dwSize = sizeof p;
    return real ? put(real->SetAllParameters(v, how)) : DS_OK;
}
STDMETHODIMP SndListener::SetDistanceFactor(D3DVALUE v, DWORD how) {
    SND_LOCK;
    p.flDistanceFactor = v;
    return real ? put(real->SetDistanceFactor(v, how)) : DS_OK;
}
STDMETHODIMP SndListener::SetDopplerFactor(D3DVALUE v, DWORD how) {
    SND_LOCK;
    p.flDopplerFactor = v;
    return real ? put(real->SetDopplerFactor(v, how)) : DS_OK;
}
STDMETHODIMP SndListener::SetOrientation(D3DVALUE fx, D3DVALUE fy, D3DVALUE fz, D3DVALUE tx, D3DVALUE ty, D3DVALUE tz,
                                         DWORD how) {
    SND_LOCK;
    p.vOrientFront = {fx, fy, fz}, p.vOrientTop = {tx, ty, tz};
    return real ? put(real->SetOrientation(fx, fy, fz, tx, ty, tz, how)) : DS_OK;
}
STDMETHODIMP SndListener::SetPosition(D3DVALUE x, D3DVALUE y, D3DVALUE z, DWORD how) {
    SND_LOCK;
    p.vPosition = {x, y, z};
    return real ? put(real->SetPosition(x, y, z, how)) : DS_OK;
}
STDMETHODIMP SndListener::SetRolloffFactor(D3DVALUE v, DWORD how) {
    SND_LOCK;
    p.flRolloffFactor = v;
    return real ? put(real->SetRolloffFactor(v, how)) : DS_OK;
}
STDMETHODIMP SndListener::SetVelocity(D3DVALUE x, D3DVALUE y, D3DVALUE z, DWORD how) {
    SND_LOCK;
    p.vVelocity = {x, y, z};
    return real ? put(real->SetVelocity(x, y, z, how)) : DS_OK;
}
STDMETHODIMP SndListener::CommitDeferredSettings() {
    SND_LOCK;
    return real ? put(real->CommitDeferredSettings()) : DS_OK;
}

// ---- the device ----
void SndDevice::lose(const char *why, HRESULT r, DWORD wait) {
    if (!real) return;
    for (SndBuffer *b : all) b->clock(), b->drop();
    if (real == first) real = nullptr;
    sndFree(real);
    lost = true;
    tryAt = GetTickCount() + wait;
    logf("sound: %s (%08lx) - the game goes on without sound until there is one; %u sounds kept", why, (unsigned long)r,
         (unsigned)all.size());
}
void SndDevice::revive() {
    const DWORD now = GetTickCount();
    if (real || (LONG)(now - tryAt) < 0) return;
    const LONGLONG t0 = perfNow();
    tryAt = now + SND_RETRY_MS;
    GUID g = guid;
    if (follow && (!g_sndDeviceID || FAILED(g_sndDeviceID(&SND_DEFAULT, &g)))) return; // (no device at all)
    HRESULT r = g_sndCreate(&g, &real, nullptr);
    if (SUCCEEDED(r)) r = real->SetCooperativeLevel(hwnd, level);
    // (the primary buffer first, as the game made it: the listener is its)
    for (int pass = 0; pass < 2 && SUCCEEDED(r); ++pass)
        for (size_t i = 0; i < all.size() && SUCCEEDED(r); ++i)
            if (all[i]->primary() == (pass == 0)) r = all[i]->again(real);
    static HRESULT told;
    if (FAILED(r)) {
        for (SndBuffer *b : all) b->drop();
        sndFree(real);
        if (r != told) logf("sound: not back yet (%08lx)", (unsigned long)r);
        told = r;
        return;
    }
    told = DS_OK;
    guid = g;
    logf("sound: back, %u sounds made anew in %.0f ms", (unsigned)all.size(),
         (double)(perfNow() - t0) * 1000 / perfFreq());
}
STDMETHODIMP SndDevice::QueryInterface(REFIID id, void **out) {
    if (!out) return E_POINTER;
    SND_LOCK;
    *out = nullptr;
    if (id != __uuidof(IUnknown) && id != SND_IID_DS) return real ? real->QueryInterface(id, out) : E_NOINTERFACE;
    *out = this;
    AddRef();
    return S_OK;
}
ULONG STDMETHODCALLTYPE SndDevice::AddRef() {
    SND_LOCK;
    return ++refs;
}
ULONG STDMETHODCALLTYPE SndDevice::Release() {
    SND_LOCK;
    const ULONG n = --refs;
    if (!n) {
        sndFree(real);
        g_sndDevices.erase(std::remove(g_sndDevices.begin(), g_sndDevices.end(), this), g_sndDevices.end());
        delete this;
    }
    return n;
}
STDMETHODIMP SndDevice::CreateSoundBuffer(LPCDSBUFFERDESC d, LPDIRECTSOUNDBUFFER *out, LPUNKNOWN outer) {
    SND_LOCK;
    if (!d || !out || outer) return DSERR_INVALIDPARAM;
    *out = nullptr;
    IDirectSoundBuffer *r = nullptr;
    if (real) {
        const HRESULT hr = real->CreateSoundBuffer(d, &r, nullptr);
        if (sndGone(hr))
            lose("the audio device is gone", hr);
        else if (FAILED(hr))
            return hr;
    }
    const bool primary = (d->dwFlags & DSBCAPS_PRIMARYBUFFER) != 0;
    if (!r && !primary && (!d->lpwfxFormat || !d->dwBufferBytes)) return DSERR_INVALIDPARAM;
    // the primary buffer is one: asked for again, DirectSound gives the same
    for (SndBuffer *b : all)
        if (primary && b->primary()) {
            sndFree(r);
            b->AddRef();
            *out = b;
            return DS_OK;
        }
    SndBuffer *b = new SndBuffer(this);
    memcpy(&b->desc, d, (std::min)((size_t)d->dwSize, sizeof b->desc)); // (an old game's may be shorter)
    b->setFormat(d->lpwfxFormat);
    b->desc.lpwfxFormat = nullptr;
    if (r) b->take(r);
    if (!r) b->caps = {sizeof b->caps, d->dwFlags | DSBCAPS_LOCSOFTWARE, d->dwBufferBytes, 0, 0};
    if (!primary) {
        b->data = std::make_shared<SndData>();
        b->data->bytes.assign(r ? b->caps.dwBufferBytes : d->dwBufferBytes,
                              (BYTE)(b->wf() && b->wf()->wBitsPerSample == 8 ? 0x80 : 0)); // silence
    }
    *out = b;
    return DS_OK;
}
STDMETHODIMP SndDevice::DuplicateSoundBuffer(LPDIRECTSOUNDBUFFER from, LPDIRECTSOUNDBUFFER *out) {
    SND_LOCK;
    if (!from || !out) return DSERR_INVALIDPARAM;
    *out = nullptr;
    const auto it = std::find(all.begin(), all.end(), static_cast<SndBuffer *>(from));
    SndBuffer *const s = it != all.end() ? *it : sndOldBuffer(from);
    if (!s || s->primary()) return DSERR_INVALIDPARAM;
    IDirectSoundBuffer *r = nullptr;
    if (real && s->real) {
        const HRESULT hr = real->DuplicateSoundBuffer(s->real, &r);
        if (sndGone(hr))
            lose("the audio device is gone", hr);
        else if (FAILED(hr))
            return hr;
    }
    SndBuffer *b = new SndBuffer(this);
    b->desc = s->desc, b->format = s->format, b->data = s->data, b->caps = s->caps;
    b->volume = s->volume, b->pan = s->pan, b->frequency = s->frequency;
    if (r) b->take(r);
    if (!r && real) b->again(real); // (what it is made from could not be made: from the kept data then)
    *out = b;
    return DS_OK;
}
STDMETHODIMP SndDevice::GetCaps(LPDSCAPS c) {
    SND_LOCK;
    if (!c || c->dwSize < sizeof *c) return DSERR_INVALIDPARAM;
    if (real) {
        const HRESULT r = real->GetCaps(c);
        if (SUCCEEDED(r)) caps = *c;
        if (!sndGone(r)) return r;
        lose("the audio device is gone", r);
    }
    *c = caps;
    c->dwSize = sizeof *c;
    return DS_OK;
}
STDMETHODIMP SndDevice::SetCooperativeLevel(HWND w, DWORD l) {
    SND_LOCK;
    hwnd = w, level = l;
    if (!real) return DS_OK;
    const HRESULT r = real->SetCooperativeLevel(w, l);
    if (!sndGone(r)) return r;
    lose("the audio device is gone", r);
    return DS_OK;
}
STDMETHODIMP SndDevice::GetSpeakerConfig(LPDWORD v) {
    SND_LOCK;
    if (!v) return DSERR_INVALIDPARAM;
    if (real) {
        const HRESULT r = real->GetSpeakerConfig(&speakers);
        if (FAILED(r) && !sndGone(r)) return r;
    }
    *v = speakers;
    return DS_OK;
}
STDMETHODIMP SndDevice::SetSpeakerConfig(DWORD v) {
    SND_LOCK;
    speakers = v;
    if (!real) return DS_OK;
    const HRESULT r = real->SetSpeakerConfig(v);
    return sndGone(r) ? DS_OK : r;
}

// ---- Windows' default device, looked at once a second by a thread of its own (the question may take its time) ----
static std::mutex g_sndNowMx;
static GUID g_sndNow; // the default device, the same twice in a row (while devices come it changes to and fro)
static DWORD WINAPI sndWatch(void *) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    GUID last = {};
    for (;;) {
        GUID g = {};
        if (FAILED(g_sndDeviceID(&SND_DEFAULT, &g))) g = {};
        if (g == last) {
            std::lock_guard<std::mutex> lk(g_sndNowMx);
            g_sndNow = g;
        }
        last = g;
        Sleep(1000);
    }
}

// ---- the game's sound taken over ----
// The game opens its sound before it loads Direct3D, and with it the mod, and in a start by hand the intro's or the
// menu's sounds are there by then. The device, the primary buffer and the listener are known places: the mod's
// objects are put there, each with the reference the game had. The sounds' own buffers lie all over the game. Their
// pointers stay as they are; their class' methods are changed instead (SndVia): a call for such a buffer goes to
// the mod's object for it, which is made with the first call - its data and state are read from the buffer.
struct SndGame { // what lies at [GM_DSOUND_OBJ]
    IDirectSound3DListener *ear;
    IDirectSoundBuffer *primary;
    IDirectSound3DBuffer *test;
    IDirectSound *ds;
};
enum SndFound { SND_NO, SND_CLOSED, SND_OPEN };
static SndFound sndFindIn(SndGame **game, GUID *guid, IDirectSoundBuffer **used, uint32_t *uses) {
    __try {
        if (*(SndPFN_Create *)GM_DSOUND_CREATE != g_sndCreate) return SND_NO;
        if (!*(const uint32_t *)GM_DSOUND_ON) return SND_CLOSED;
        SndGame *const g = *(SndGame **)GM_DSOUND_OBJ;
        if (!g || !g->ear || !g->primary || !g->ds) return SND_NO;
        const uint32_t *const ch = (const uint32_t *)GM_DSOUND_CHANNELS, n = ch[0], at = *(const uint32_t *)GM_DSOUND_INDEX;
        if (n > 256 || at > 7) return SND_NO;
        for (uint32_t i = 0; i < n; ++i)
            if (ch[1 + i] && *(IDirectSoundBuffer **)(uintptr_t)ch[1 + i]) used[(*uses)++] = *(IDirectSoundBuffer **)(uintptr_t)ch[1 + i];
        *guid = *(const GUID *)(GM_DSOUND_LIST + at * GM_DSOUND_LIST_SIZE);
        *game = g;
        return SND_OPEN;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return SND_NO;
    }
}
static SndFound sndFind(SndGame **game, GUID *guid, std::vector<IDirectSoundBuffer *> *used) {
    IDirectSoundBuffer *b[256] = {};
    uint32_t n = 0;
    const SndFound f = sndFindIn(game, guid, b, &n);
    used->assign(b, b + n);
    return f;
}

static std::unordered_map<void *, SndBuffer *> g_sndOld; // by the game's pointer: a buffer's, or its place's
static SndDevice *g_sndOldDevice;
enum { SND_BUFFER_METHODS = 21, SND_3D_METHODS = 21 };
template <class C> struct SndClass { // what stood in the class' table of methods
    static void *orig[SND_BUFFER_METHODS];
};
template <class C> void *SndClass<C>::orig[SND_BUFFER_METHODS];

static SndBuffer *sndOldBuffer(IDirectSoundBuffer *o) {
    SND_LOCK;
    if (!o || !g_sndOldDevice) return nullptr;
    const auto it = g_sndOld.find(o);
    if (it != g_sndOld.end()) return it->second;
    DSBCAPS c = {};
    c.dwSize = sizeof c;
    if (FAILED(o->GetCaps(&c)) || (c.dwFlags & DSBCAPS_PRIMARYBUFFER)) return nullptr;
    SndBuffer *b = new SndBuffer(g_sndOldDevice);
    b->old = b->real = o;
    b->caps = c;
    b->desc.dwSize = sizeof(DSBUFFERDESC1);
    b->desc.dwFlags = c.dwFlags & ~(DWORD)(DSBCAPS_LOCHARDWARE | DSBCAPS_LOCSOFTWARE);
    b->desc.dwBufferBytes = c.dwBufferBytes;
    BYTE f[256] = {};
    DWORD n = 0;
    if (SUCCEEDED(o->GetFormat((LPWAVEFORMATEX)f, sizeof f, &n)) && n >= sizeof(PCMWAVEFORMAT)) b->setFormat((const WAVEFORMATEX *)f);
    b->data = std::make_shared<SndData>();
    b->data->bytes.assign(c.dwBufferBytes, (BYTE)(b->wf() && b->wf()->wBitsPerSample == 8 ? 0x80 : 0));
    void *p = nullptr;
    if (SUCCEEDED(o->Lock(0, 0, &p, &n, nullptr, nullptr, DSBLOCK_ENTIREBUFFER))) {
        memcpy(b->data->bytes.data(), p, (std::min)(n, c.dwBufferBytes));
        o->Unlock(p, 0, nullptr, 0);
        b->start = (BYTE *)p;
    }
    if (c.dwFlags & DSBCAPS_CTRLVOLUME) o->GetVolume(&b->volume);
    if (c.dwFlags & DSBCAPS_CTRLPAN) o->GetPan(&b->pan);
    if (c.dwFlags & DSBCAPS_CTRLFREQUENCY) o->GetFrequency(&b->frequency);
    DWORD st = 0;
    if (SUCCEEDED(o->GetStatus(&st)) && !(st & DSBSTATUS_BUFFERLOST)) {
        b->playing = (st & DSBSTATUS_PLAYING) != 0;
        b->flags = st & DSBSTATUS_LOOPING ? DSBPLAY_LOOPING : 0;
        o->GetCurrentPosition(&b->at, nullptr);
    }
    b->since = perfNow();
    IDirectSound3DBuffer *t = nullptr;
    if ((c.dwFlags & DSBCAPS_CTRL3D) && SUCCEEDED(o->QueryInterface(SND_IID_3D, (void **)&t)) && t) {
        b->hasThree = true;
        b->three.p.dwSize = sizeof b->three.p;
        t->GetAllParameters(&b->three.p);
        b->oldThree = b->three.real = t;
        g_sndOld[t] = b;
        t->Release(); // (it lives as long as the game's buffer)
    }
    g_sndOld[o] = b;
    if (g_sndOldDevice->lost) { // first seen after the loss: the game's own is dead already
        b->drop();
        if (g_sndOldDevice->real) b->again(g_sndOldDevice->real);
    }
    return b;
}
template <class C> static C *sndOld(IUnknown *o);
template <> SndBuffer *sndOld<SndBuffer>(IUnknown *o) { return sndOldBuffer((IDirectSoundBuffer *)o); }
template <> SndBuffer3D *sndOld<SndBuffer3D>(IUnknown *o) {
    SND_LOCK;
    auto it = g_sndOld.find(o);
    if (it == g_sndOld.end()) { // its buffer was not seen yet
        IDirectSoundBuffer *b = nullptr;
        if (FAILED(o->QueryInterface(SND_IID_BUFFER, (void **)&b)) || !b) return nullptr;
        sndOldBuffer(b);
        b->Release();
        it = g_sndOld.find(o);
    }
    return it == g_sndOld.end() ? nullptr : &it->second->three;
}

// A method of DirectSound's own class, for every object of it. The mod's own calls go through (g_sndDepth); one of
// the game's is for a buffer from before the mod: to the mod's object for it.
template <int I, auto M> struct SndVia;
template <int I, class C, class... A, HRESULT (STDMETHODCALLTYPE C::*M)(A...)> struct SndVia<I, M> {
    static HRESULT STDMETHODCALLTYPE call(IUnknown *self, A... a) {
        std::lock_guard<std::recursive_mutex> lk(g_sndMx);
        C *const o = g_sndDepth ? nullptr : sndOld<C>(self);
        if (o) return (o->*M)(a...);
        return ((HRESULT(STDMETHODCALLTYPE *)(IUnknown *, A...))SndClass<C>::orig[I])(self, a...);
    }
};
// The references are the game's object's own; with the last one the mod's object goes too.
template <class C> static ULONG STDMETHODCALLTYPE sndOldRelease(IUnknown *self) {
    std::lock_guard<std::recursive_mutex> lk(g_sndMx);
    const bool game = !g_sndDepth;
    SndBuffer *b = nullptr;
    if (game) {
        const auto it = g_sndOld.find(self);
        if (it != g_sndOld.end()) b = it->second;
    }
    ++g_sndDepth;
    const ULONG n = ((ULONG(STDMETHODCALLTYPE *)(IUnknown *))SndClass<C>::orig[2])(self);
    if (!n && b) {
        g_sndOld.erase(self);
        if (self == (IUnknown *)b->old) {
            if (b->oldThree) g_sndOld.erase(b->oldThree);
            delete b;
        } else { // its place alone was given back
            if (b->three.real == b->oldThree) b->three.real = nullptr;
            b->oldThree = nullptr;
        }
    }
    --g_sndDepth;
    return n;
}

// puts the mod's methods into the table an object's class has
template <class C> static bool sndPatch(IUnknown *o, void *const *mine) {
    void **const table = *(void ***)o;
    if (SndClass<C>::orig[2]) return true;
    DWORD was = 0;
    if (!VirtualProtect(table, SND_BUFFER_METHODS * sizeof(void *), PAGE_READWRITE, &was)) return false;
    for (int i = 0; i < SND_BUFFER_METHODS; ++i) SndClass<C>::orig[i] = table[i];
    for (int i = 0; i < SND_BUFFER_METHODS; ++i)
        if (mine[i]) table[i] = mine[i];
    VirtualProtect(table, SND_BUFFER_METHODS * sizeof(void *), was, &was);
    return true;
}
#define SND_VIA(i, cls, name) (void *)&SndVia<i, &cls::name>::call
// (QueryInterface, AddRef and Initialize stay DirectSound's)
static void *const g_sndBufferMine[SND_BUFFER_METHODS] = {
    nullptr,
    nullptr,
    (void *)&sndOldRelease<SndBuffer>,
    SND_VIA(3, SndBuffer, GetCaps),
    SND_VIA(4, SndBuffer, GetCurrentPosition),
    SND_VIA(5, SndBuffer, GetFormat),
    SND_VIA(6, SndBuffer, GetVolume),
    SND_VIA(7, SndBuffer, GetPan),
    SND_VIA(8, SndBuffer, GetFrequency),
    SND_VIA(9, SndBuffer, GetStatus),
    nullptr,
    SND_VIA(11, SndBuffer, Lock),
    SND_VIA(12, SndBuffer, Play),
    SND_VIA(13, SndBuffer, SetCurrentPosition),
    SND_VIA(14, SndBuffer, SetFormat),
    SND_VIA(15, SndBuffer, SetVolume),
    SND_VIA(16, SndBuffer, SetPan),
    SND_VIA(17, SndBuffer, SetFrequency),
    SND_VIA(18, SndBuffer, Stop),
    SND_VIA(19, SndBuffer, Unlock),
    SND_VIA(20, SndBuffer, Restore),
};
static void *const g_snd3DMine[SND_3D_METHODS] = {
    nullptr,
    nullptr,
    (void *)&sndOldRelease<SndBuffer3D>,
    SND_VIA(3, SndBuffer3D, GetAllParameters),
    SND_VIA(4, SndBuffer3D, GetConeAngles),
    SND_VIA(5, SndBuffer3D, GetConeOrientation),
    SND_VIA(6, SndBuffer3D, GetConeOutsideVolume),
    SND_VIA(7, SndBuffer3D, GetMaxDistance),
    SND_VIA(8, SndBuffer3D, GetMinDistance),
    SND_VIA(9, SndBuffer3D, GetMode),
    SND_VIA(10, SndBuffer3D, GetPosition),
    SND_VIA(11, SndBuffer3D, GetVelocity),
    SND_VIA(12, SndBuffer3D, SetAllParameters),
    SND_VIA(13, SndBuffer3D, SetConeAngles),
    SND_VIA(14, SndBuffer3D, SetConeOrientation),
    SND_VIA(15, SndBuffer3D, SetConeOutsideVolume),
    SND_VIA(16, SndBuffer3D, SetMaxDistance),
    SND_VIA(17, SndBuffer3D, SetMinDistance),
    SND_VIA(18, SndBuffer3D, SetMode),
    SND_VIA(19, SndBuffer3D, SetPosition),
    SND_VIA(20, SndBuffer3D, SetVelocity),
};
// A buffer of the mod's own shows where the tables are: also when the game has none yet, or none with a place.
static bool sndTables(IDirectSound *ds) {
    PCMWAVEFORMAT f = {{WAVE_FORMAT_PCM, 1, 22050, 44100, 2}, 16};
    DSBUFFERDESC1 d = {sizeof d, DSBCAPS_CTRL3D | DSBCAPS_CTRLVOLUME, 4410, 0, (LPWAVEFORMATEX)&f};
    IDirectSoundBuffer *b = nullptr;
    IDirectSound3DBuffer *t = nullptr;
    bool ok = SUCCEEDED(ds->CreateSoundBuffer((LPCDSBUFFERDESC)&d, &b, nullptr)) && b;
    ok = ok && SUCCEEDED(b->QueryInterface(SND_IID_3D, (void **)&t)) && t;
    ok = ok && sndPatch<SndBuffer>(b, g_sndBufferMine) && sndPatch<SndBuffer3D>(t, g_snd3DMine);
    if (t) t->Release();
    if (b) b->Release();
    return ok;
}

static SndDevice *sndDevice(IDirectSound *real, const GUID *g) {
    SndDevice *d = new SndDevice;
    d->real = real;
    d->caps.dwSize = sizeof d->caps;
    real->GetCaps(&d->caps);
    GUID def = {};
    const bool known = g_sndDeviceID && SUCCEEDED(g_sndDeviceID(&SND_DEFAULT, &def));
    d->follow = known && (!g || *g == def || *g == GUID_NULL);
    d->guid = g && *g != GUID_NULL ? *g : def;
    g_sndDevices.push_back(d);
    return d;
}
static HRESULT WINAPI sndCreate(LPCGUID g, LPDIRECTSOUND *out, LPUNKNOWN outer) {
    if (!out) return DSERR_INVALIDPARAM;
    *out = nullptr;
    IDirectSound *r = nullptr;
    const HRESULT hr = g_sndCreate(g, &r, outer);
    if (FAILED(hr)) return hr;
    SND_LOCK;
    *out = sndDevice(r, g);
    return DS_OK;
}
static bool sndAdopt(SndGame *g, const GUID &guid, const std::vector<IDirectSoundBuffer *> &used) {
    SND_LOCK;
    if (!sndTables(g->ds)) return false;
    SndDevice *d = sndDevice(g->ds, &guid);
    d->hwnd = *(HWND *)GM_HWND, d->level = DSSCL_PRIORITY; // (as the game sets it)
    SndBuffer *b = new SndBuffer(d);
    b->desc.dwSize = sizeof(DSBUFFERDESC1); // (as the game's own: without an algorithm)
    b->desc.dwFlags = DSBCAPS_PRIMARYBUFFER | DSBCAPS_CTRL3D;
    BYTE f[256] = {};
    DWORD n = 0;
    if (SUCCEEDED(g->primary->GetFormat((LPWAVEFORMATEX)f, sizeof f, &n)) && n >= sizeof(PCMWAVEFORMAT))
        b->setFormat((const WAVEFORMATEX *)f);
    b->take(g->primary);
    b->refs = 2; // the game's two: the buffer and its listener
    b->hasEar = true;
    b->ear.real = g->ear;
    b->ear.p.dwSize = sizeof b->ear.p;
    b->ear.real->GetAllParameters(&b->ear.p);
    d->first = g->ds;
    g_sndOldDevice = d;
    for (IDirectSoundBuffer *o : used) sndOldBuffer(o);
    g->ds = d, g->primary = b, g->ear = &b->ear;
    return true;
}
// true: the game's DirectSound goes through the mod
bool soundHook() {
    static int state = -1; // -1: to be done, 0: not, 1: done
    if (state >= 0) return state == 1;
    if (!GetPrivateProfileIntW(L"vr", L"sound_keep", 1, (g_dir + L"mw4vr.ini").c_str())) return state = 0, false;
    HMODULE m = GetModuleHandleW(L"dsound.dll");
    g_sndCreate = m ? (SndPFN_Create)GetProcAddress(m, "DirectSoundCreate") : nullptr;
    g_sndDeviceID = m ? (SndPFN_DeviceID)GetProcAddress(m, "GetDeviceID") : nullptr;
    SndGame *g = nullptr;
    GUID guid = {};
    std::vector<IDirectSoundBuffer *> used;
    CRITICAL_SECTION *const cs = (CRITICAL_SECTION *)GM_DSOUND_CS; // (the game's other threads play sounds too)
    SndFound found = g_sndCreate ? sndFind(&g, &guid, &used) : SND_NO;
    if (found == SND_OPEN) {
        EnterCriticalSection(cs);
        found = sndFind(&g, &guid, &used);
        if (found == SND_OPEN && !sndAdopt(g, guid, used)) found = SND_NO;
        LeaveCriticalSection(cs);
    }
    state = found != SND_NO;
    if (state) {
        *(SndPFN_Create *)GM_DSOUND_CREATE = sndCreate;
        logf("sound: [vr] sound_keep - %s, %u sounds in use", found == SND_OPEN ? "the game's open sound was taken over" : "ready before the game opens its sound",
             (unsigned)used.size());
    } else {
        logf("sound: [vr] sound_keep NOT on: the game's DirectSound was not found or could not be taken over");
    }
    return state == 1;
}

void soundFrame() {
    if (!soundHook() || g_sndDevices.empty()) return;
    static int drop = -1;
    static DWORD dropAt;
    static bool told, watch;
    if (drop < 0) drop = GetPrivateProfileIntW(L"debug", L"sound_drop", 0, (g_dir + L"mw4vr.ini").c_str());
    const DWORD now = GetTickCount();
    GUID def;
    {
        std::lock_guard<std::mutex> lk(g_sndNowMx);
        def = g_sndNow;
    }
    SND_LOCK;
    for (SndDevice *d : g_sndDevices) {
        if (d->all.empty()) continue; // (one the game only asks for its abilities)
        if (!told)
            logf("sound: [vr] sound_keep - the game's sound goes through the mod, %u sounds so far; it plays on %s",
                 (unsigned)d->all.size(), d->follow ? "Windows' default device and goes along with it" : "a device chosen in the game");
        told = true;
        if (!watch && d->follow && g_sndDeviceID) {
            watch = true;
            HANDLE t = CreateThread(nullptr, 0, sndWatch, nullptr, 0, nullptr);
            if (t) CloseHandle(t);
        }
        if (drop > 0 && !dropAt) dropAt = now;
        if (drop > 0 && now - dropAt >= (DWORD)drop * 1000) {
            dropAt = now;
            d->lose("[debug] sound_drop", DS_OK, SND_DROP_MS);
        }
        if (d->real && d->follow && def != GUID_NULL && def != d->guid) d->lose("Windows plays on another device now", DS_OK, 0);
        d->revive();
    }
}
