#include <pthread.h>
/* DirectInput (DINPUT.dll, IDirectInputA / IDirectInputDeviceA/2A): keyboard and mouse. */
#include "rt.h"
#include "input.h"

#define K(name) static uint32_t name(CPU *c, const uint32_t *a)
#define DIERR_NOTACQUIRED 0x8007000cu
#define DIERR_DEVICENOTREG 0x80040154u
#define DIERR_INVALIDPARAM 0x80070057u
#define DIERR_NOTFOUND 0x80070002u
#define DI_BUFFEROVERFLOW 1u

/* ---- DirectInput force feedback constants ---- */
#define DIDC_FORCEFEEDBACK 0x00000100u
#define DIEFF_OBJECTIDS 0x00000001u
#define DIEFF_OBJECTOFFSETS 0x00000002u
#define DIEFF_CARTESIAN 0x00000008u
#define DIEFF_POLAR 0x00000010u
#define DIEFF_SPHERICAL 0x00000020u
#define DIEP_START 0x00000001u
#define DIEP_NORESTART 0x00000002u
#define DIEP_NODOWNLOAD 0x00000004u
#define DIGFFS_POWERON 0x01u
#define DIGFFS_POWEROFF 0x02u
#define DIGFFS_ACTIVE 0x10u
#define DIGFFS_EMPTY 0x20u
#define DISFFC_RESET 0x01u
#define DISFFC_STOPALL 0x08u
#define DIEGES_PLAYING 0x01u
#define DIEGES_EMULATED 0x02u
#define DI_FFNOMINALMAX 10000

/* [YELLOW] DIFEF_* type bits: guessed from standard dinput.h; only used to filter EnumEffects */
#define DIFEF_CONSTANT 0x00000001u
#define DIFEF_RAMP 0x00000002u
#define DIFEF_PERIODIC 0x00000004u
#define DIFEF_SPRING 0x00000008u
#define DIFEF_DAMPER 0x00000010u
#define DIFEF_INERTIA 0x00000020u
#define DIFEF_FRICTION 0x00000040u
#define DIFEF_CUSTOM 0x00000080u

enum { DEV_KEYBOARD, DEV_MOUSE, DEV_JOY };
typedef struct Eff {
    bool used;
    int dev_kind, pad;
    uint32_t obj;
    uint8_t guid[16];
    uint32_t type, duration, sample_period, gain, trigger, repeat, caxes, cbparams, start_delay;
    uint32_t axes_ofs, dir_ofs, env_ofs, params_ofs;   /* guest pointer copies */
    int32_t dir0;
    bool started, paused;
    uint32_t started_ms;
    int refs;
} Eff;
#define MAX_EFF 32
static Eff effs[MAX_EFF];
typedef struct Dev { int kind, pad; bool acquired; uint32_t buffer_size, seen, data_size; int32_t lo[8], hi[8]; int ff_paused; } Dev;

void inlog(const char *api, int kind, uint32_t caller);
static uint32_t vt_di, vt_dev, vt_eff;
#define JOY_GUID1 0x4e465030u

/* standard DirectInput effect GUIDs (memory layout: LE d1/d2/d3, BE d4) */
static const struct { uint8_t g[16]; const char *name; uint32_t type; int kind; } FXT[] = {
    {{0x60,0x2b,0x1d,0x6f,0xcf,0xd5,0xcf,0x11,0xa5,0xd6,0x44,0x45,0x53,0x54,0x00,0x00}, "Constant Force",  DIFEF_CONSTANT, 0},
    {{0x61,0x2b,0x1d,0x6f,0xcf,0xd5,0xcf,0x11,0xa5,0xd6,0x44,0x45,0x53,0x54,0x00,0x00}, "Ramp Force",       DIFEF_RAMP,     1},
    {{0x62,0x2b,0x1d,0x6f,0xcf,0xd5,0xcf,0x11,0xa5,0xd6,0x44,0x45,0x53,0x54,0x00,0x00}, "Square",           DIFEF_PERIODIC, 2},
    {{0x63,0x2b,0x1d,0x6f,0xcf,0xd5,0xcf,0x11,0xa5,0xd6,0x44,0x45,0x53,0x54,0x00,0x00}, "Sine",             DIFEF_PERIODIC, 2},
    {{0x64,0x2b,0x1d,0x6f,0xcf,0xd5,0xcf,0x11,0xa5,0xd6,0x44,0x45,0x53,0x54,0x00,0x00}, "Triangle",         DIFEF_PERIODIC, 2},
    {{0x65,0x2b,0x1d,0x6f,0xcf,0xd5,0xcf,0x11,0xa5,0xd6,0x44,0x45,0x53,0x54,0x00,0x00}, "Sawtooth Up",      DIFEF_PERIODIC, 2},
    {{0x66,0x2b,0x1d,0x6f,0xcf,0xd5,0xcf,0x11,0xa5,0xd6,0x44,0x45,0x53,0x54,0x00,0x00}, "Sawtooth Down",    DIFEF_PERIODIC, 2},
    {{0x67,0x2b,0x1d,0x6f,0xcf,0xd5,0xcf,0x11,0xa5,0xd6,0x44,0x45,0x53,0x54,0x00,0x00}, "Spring",           DIFEF_SPRING,   3},
    {{0x68,0x2b,0x1d,0x6f,0xcf,0xd5,0xcf,0x11,0xa5,0xd6,0x44,0x45,0x53,0x54,0x00,0x00}, "Damper",           DIFEF_DAMPER,   3},
    {{0x69,0x2b,0x1d,0x6f,0xcf,0xd5,0xcf,0x11,0xa5,0xd6,0x44,0x45,0x53,0x54,0x00,0x00}, "Inertia",          DIFEF_INERTIA,  3},
    {{0x6a,0x2b,0x1d,0x6f,0xcf,0xd5,0xcf,0x11,0xa5,0xd6,0x44,0x45,0x53,0x54,0x00,0x00}, "Friction",         DIFEF_FRICTION, 3},
    {{0x6b,0x2b,0x1d,0x6f,0xcf,0xd5,0xcf,0x11,0xa5,0xd6,0x44,0x45,0x53,0x54,0x00,0x00}, "Custom Force",     DIFEF_CUSTOM,   4},
};
static int fx_find(const uint8_t *gb) {
    for (int i = 0; i < (int)(sizeof FXT / sizeof FXT[0]); i++)
        if (!memcmp(gb, FXT[i].g, 16)) return i;
    /* [YELLOW] Unknown/custom effect GUID: fall back to constant force instead of failing CreateEffect */
    return 0;
}

/* ---- IDirectInputA ---- */
K(QI_di) { return E_NOINTERFACE; }
K(AddRef) { return 1; }
K(Release) { return 0; }
K(CreateDevice) {   /* (this, rguid, lplpDev, outer) */
    Dev *d = calloc(1, sizeof *d);
    /* GUID_SysKeyboard 6F1D2B61-..., GUID_SysMouse 6F1D2B60-... */
    if (rd32(a[1]) == 0x6f1d2b61u) d->kind = DEV_KEYBOARD;
    else if (rd32(a[1]) == 0x6f1d2b60u) d->kind = DEV_MOUSE;
    else if ((rd32(a[1]) & 0xfffffff0u) == JOY_GUID1) {
        d->kind = DEV_JOY; d->pad = rd32(a[1]) & 15;
        for (int k = 0; k < 8; k++) { d->lo[k] = 0; d->hi[k] = 65535; }
    }
    else { LOG("DirectInput CreateDevice: unknown device %08x", rd32(a[1])); free(d); return DIERR_DEVICENOTREG; }
    d->seen = keyev_count;
    wr32(a[2], com_new(vt_dev, d));
    TRACE("DirectInput CreateDevice %s", d->kind == DEV_KEYBOARD ? "keyboard" : "mouse");
    return COM_OK;
}
/* Controllers appear as DirectInput joysticks laid out like a DualSense/DualShock under Windows
   DirectInput (so bindings saved by the Windows version keep working):
   X/Y left stick, Z/Rz right stick, Rx/Ry L2/R2, buttons Square Cross Circle Triangle L1 R1 L2 R2
   Create Options L3 R3 PS Touchpad, POV = d-pad. Instance GUID: JOY_GUID1+index, fixed rest. */
K(EnumDevices) {   /* (this, type, callback, ref, flags) */
    TRACE("DirectInput EnumDevices type=%u", a[1]);
    uint32_t type = a[1] & 0xff;
    if (type == 0 || type == 3) {
        /* the system keyboard first, as Windows lists it: the controls screen finds the keyboard in this
           list (without it no key could be assigned) */
        uint32_t p = host_alloc(580);
        memset(MEM + p, 0, 580);
        wr32(p, 580);
        static const uint8_t sysk[16] = {0x61, 0x2b, 0x1d, 0x6f, 0xa0, 0xd5, 0xcf, 0x11, 0xbf, 0xc7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00};   /* GUID_SysKeyboard */
        memcpy(MEM + p + 4, sysk, 16); memcpy(MEM + p + 20, sysk, 16);
        wr32(p + 36, 0x0403);   /* DIDEVTYPE_KEYBOARD, DIDEVTYPEKEYBOARD_PCENH */
        snprintf((char *)MEM + p + 40, 260, "%s", "Keyboard");
        snprintf((char *)MEM + p + 300, 260, "%s", "Keyboard");
        uint32_t args[2] = {p, a[3]};
        if (!call_guest(c, a[2], 2, args)) return COM_OK;   /* DIENUM_STOP */
    }
    if (type != 0 && type != 4) return COM_OK;   /* all devices / DIDEVTYPE_JOYSTICK */
    for (int i = 0; i < MAX_PADS; i++) {
        SDL_Gamepad *g = pads[i];
        if (!g) continue;
        uint32_t p = host_alloc(580);
        memset(MEM + p, 0, 580);
        wr32(p, 580);
        wr32(p + 4, JOY_GUID1 + i); wr16(p + 8, 0x3c7c); wr16(p + 10, 0x11d3);
        memcpy(MEM + p + 12, "NFSPUPAD", 8);
        wr32(p + 20, 0x0ce6054c); memcpy(MEM + p + 28, "\0\0PIDVID", 8);   /* product GUID like Windows makes it */
        wr32(p + 36, 0x00010404);   /* DIDEVTYPE_JOYSTICK, gamepad subtype, HID */
        snprintf((char *)MEM + p + 40, 260, "%s", "Wireless Controller");
        snprintf((char *)MEM + p + 300, 260, "%s", "Wireless Controller");
        uint32_t args[2] = {p, a[3]};
        if (!call_guest(c, a[2], 2, args)) break;   /* DIENUM_STOP */
    }
    return COM_OK;
}
K(GetDeviceStatus) { return 1; /* DI_NOTATTACHED */ }
K(Initialize_di) { return COM_OK; }

/* ---- IDirectInputDevice ---- */
static Dev *dev(uint32_t this) { return com_host(this); }
K(QI_dev) {
    /* IID_IDirectInputDevice2A 5944E682-C92E-11CF-BFC7-444553540000: same object (vtable has the 2A methods) */
    if (rd32(a[1]) == 0x5944e682u || rd32(a[1]) == 0x5944e680u) { wr32(a[2], a[0]); return COM_OK; }
    wr32(a[2], 0);
    return E_NOINTERFACE;
}
K(GetCapabilities) {
    uint32_t p = a[1];
    Dev *d = dev(a[0]);
    inlog("GetCapabilities", d->kind, rd32(c->r[ESP]));
    /* [YELLOW] DIDC_FORCEFEEDBACK: advertised for every joystick; SDL_RumbleGamepad decides at runtime
       whether the physical controller actually has rumble motors */
    wr32(p + 4, 0x00000001 | (d->kind == DEV_JOY ? DIDC_FORCEFEEDBACK : 0));   /* DIDC_ATTACHED */
    wr32(p + 8, d->kind == DEV_KEYBOARD ? 0x0403 : d->kind == DEV_MOUSE ? 0x0202 : 0x00010404);   /* DirectInput 5 device types */
    wr32(p + 12, d->kind == DEV_KEYBOARD ? 0 : d->kind == DEV_MOUSE ? 3 : 6);
    wr32(p + 16, d->kind == DEV_KEYBOARD ? 128 : d->kind == DEV_MOUSE ? 4 : 14);
    wr32(p + 20, d->kind == DEV_JOY ? 1 : 0);
    return COM_OK;
}
/* joystick objects: 0..5 axes (X Y Z Rx Ry Rz), 6..19 buttons, 20 POV; returns false if filtered out */
static bool fill_obj(uint32_t p, int k, uint32_t flags) {
    static const uint32_t axis_guid[6] = {0xa36d02e0, 0xa36d02e1, 0xa36d02e2, 0xa36d02f4, 0xa36d02f5, 0xa36d02e3};
    static const char *axis_name[6] = {"X Axis", "Y Axis", "Z Axis", "X Rotation", "Y Rotation", "Z Rotation"};
    uint32_t size = rd32(p) ? rd32(p) : 316;
    memset(MEM + p + 4, 0, size - 4);
    uint32_t type, ofs, guid;
    char name[32];
    if (k < 6) {
        ofs = 4 * k; type = 0x00000002u | ((uint32_t)k << 8); guid = axis_guid[k];   /* DIDFT_ABSAXIS */
        snprintf(name, sizeof name, "%s", axis_name[k]);
        if (flags && !(flags & 3)) return false;
    } else if (k < 20) {
        ofs = 48 + (k - 6); type = 0x00000008u | ((uint32_t)(k - 6) << 8); guid = 0xa36d02f0;   /* DIDFT_PSHBUTTON */
        snprintf(name, sizeof name, "Button %d", k - 5);
        if (flags && !(flags & 0xc)) return false;
    } else {
        ofs = 32; type = 0x00000010u; guid = 0xa36d02f2;
        snprintf(name, sizeof name, "Hat Switch");
        if (flags && !(flags & 0x10)) return false;
    }
    wr32(p + 4, guid); wr16(p + 8, 0xc9f3); wr16(p + 10, 0x11cf);
    memcpy(MEM + p + 12, "\xbf\xc7\x44\x45\x53\x54\x00\x00", 8);
    wr32(p + 20, ofs); wr32(p + 24, type);
    snprintf((char *)MEM + p + 32, 260, "%s", name);
    return true;
}
/* our joystick layout is DIJOYSTATE: X=0 Y=4 Z=8 Rx=12 Ry=16 Rz=20, POV 32, buttons 48.. */
K(EnumObjects) {   /* (this, callback, ref, flags) */
    Dev *d = dev(a[0]);
    inlog("EnumObjects", d->kind, rd32(c->r[ESP]));
    if (d->kind != DEV_JOY) return COM_OK;
    uint32_t p = host_alloc(316);
    for (int k = 0; k < 21; k++) {
        wr32(p, 316);
        if (!fill_obj(p, k, a[3] & 0x1f)) continue;
        uint32_t args[2] = {p, a[2]};
        if (!call_guest(c, a[1], 2, args)) break;
    }
    return COM_OK;
}
K(GetObjectInfo) {   /* (this, pdidoi, dwObj, dwHow): DIPH_BYOFFSET 1, DIPH_BYID 2 */
    Dev *d = dev(a[0]);
    inlog("GetObjectInfo", d->kind, rd32(c->r[ESP]));
    if (d->kind != DEV_JOY) return 0x80070057u;
    for (int k = 0; k < 21; k++) {
        uint32_t ofs = k < 6 ? 4 * k : k < 20 ? 48 + (k - 6) : 32;
        uint32_t id = k < 6 ? (0x2u | (k << 8)) : k < 20 ? (0x8u | ((k - 6) << 8)) : 0x10u;
        if ((a[3] == 1 && a[2] == ofs) || (a[3] == 2 && (a[2] & 0xffff1f) == (id & 0xffff1f))) { fill_obj(a[1], k, 0); return COM_OK; }
    }
    return 0x80070002u;   /* DIERR_OBJECTNOTFOUND */
}
K(GetProperty) { Dev *d = dev(a[0]); if (d->kind == DEV_JOY) { static int lg; if (lg++ < 40) LOG("joystick GetProperty %u how %u obj %#x", a[1], rd32(a[2] + 12), rd32(a[2] + 8)); } return 0x80070057u; }
K(SetProperty) {   /* (this, rguidProp, header): DIPROP_BUFFERSIZE = 1, DIPROP_RANGE = 4 */
    Dev *d = dev(a[0]);
    if (d->kind == DEV_JOY) { static int lg; if (lg++ < 40) LOG("joystick SetProperty %u how %u obj %#x data %d %d", a[1], rd32(a[2] + 12), rd32(a[2] + 8), (int32_t)rd32(a[2] + 16), (int32_t)rd32(a[2] + 20)); }
    if (a[1] == 1) d->buffer_size = rd32(a[2] + 16);
    if (a[1] == 4 && d->kind == DEV_JOY) {
        uint32_t how = rd32(a[2] + 12), obj = rd32(a[2] + 8);
        int32_t lo = rd32(a[2] + 16), hi = rd32(a[2] + 20);
        for (int k = 0; k < 8; k++)
            if (how == 0 || (how == 1 && obj == (uint32_t)(4 * k))) { d->lo[k] = lo; d->hi[k] = hi; }
    }
    return COM_OK;
}
/* debug: NFS_INLOG=1 logs every 2 s which input calls the game makes, from where, how often */
void inlog(const char *api, int kind, uint32_t caller) {
    static int on = -1; if (on < 0) on = getenv("NFS_INLOG") != NULL;
    if (!on) return;
    enum { N = 48 };
    static struct { const char *api; int kind; uint32_t caller, n; } t[N]; static int nt; static uint64_t t0;
    static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
    pthread_mutex_lock(&m);
    int i; for (i = 0; i < nt && !(t[i].api == api && t[i].kind == kind && t[i].caller == caller); i++) {}
    if (i == nt && nt < N) { t[nt].api = api; t[nt].kind = kind; t[nt].caller = caller; t[nt].n = 0; nt++; }
    if (i < N) t[i].n++;
    uint64_t now = clock_gettime_nsec_np(CLOCK_UPTIME_RAW); if (!t0) t0 = now;
    if (now - t0 > 2000000000ull) {
        for (int k = 0; k < nt; k++) if (t[k].n) LOG("input: %s dev%d from %#x: %u in 2 s", t[k].api, t[k].kind, t[k].caller, t[k].n);
        for (int k = 0; k < nt; k++) t[k].n = 0;
        t0 = now;
    }
    pthread_mutex_unlock(&m);
}
K(Acquire) { Dev *d = dev(a[0]); inlog("Acquire", d->kind, rd32(c->r[ESP])); if (!d->acquired) d->seen = keyev_count; d->acquired = true; return COM_OK; }
K(Unacquire) { inlog("Unacquire", dev(a[0])->kind, rd32(c->r[ESP])); dev(a[0])->acquired = false; return COM_OK; }
static int32_t axis(Dev *d, int k, int v, bool trigger) {   /* SDL -32768..32767 (triggers 0..32767) -> range */
    double t = trigger ? v / 32767.0 : (v + 32768) / 65535.0;
    return d->lo[k] + (int32_t)((double)(d->hi[k] - d->lo[k]) * t + 0.5);
}
static void joy_state(Dev *d, uint32_t out, uint32_t n) {
    uint8_t st[272] = {0};
    SDL_Gamepad *g = d->pad < MAX_PADS ? pads[d->pad] : NULL;
    int32_t ax[8];
    int sx = g ? SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTX) : 0, sy = g ? SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTY) : 0;
    int rx = g ? SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_RIGHTX) : 0, ry = g ? SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_RIGHTY) : 0;
    int l2 = g ? SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) : 0, r2 = g ? SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) : 0;
    ax[0] = axis(d, 0, sx, false); ax[1] = axis(d, 1, sy, false); ax[2] = axis(d, 2, rx, false);
    ax[3] = axis(d, 3, l2, true); ax[4] = axis(d, 4, r2, true); ax[5] = axis(d, 5, ry, false);
    memcpy(st, ax, 24);
    uint32_t pov = 0xffffffffu;
    if (g) {
        bool u = SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_DPAD_UP), dn = SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_DPAD_DOWN);
        bool l = SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_DPAD_LEFT), r = SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
        int dx = r - l, dy = dn - u;
        static const int dirs[3][3] = {{31500, 0, 4500}, {27000, -1, 9000}, {22500, 18000, 13500}};
        int v = dirs[dy + 1][dx + 1];
        if (v >= 0) pov = v;
        static const int map[14] = {SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_NORTH,
            SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, -1, -1, SDL_GAMEPAD_BUTTON_BACK,
            SDL_GAMEPAD_BUTTON_START, SDL_GAMEPAD_BUTTON_LEFT_STICK, SDL_GAMEPAD_BUTTON_RIGHT_STICK, SDL_GAMEPAD_BUTTON_GUIDE,
            SDL_GAMEPAD_BUTTON_TOUCHPAD};
        for (int b = 0; b < 14; b++) {
            bool on = map[b] >= 0 ? SDL_GetGamepadButton(g, map[b]) : (b == 6 ? l2 > 8000 : r2 > 8000);
            st[48 + b] = on ? 0x80 : 0;
        }
    }
    memcpy(st + 32, &pov, 4);
    memset(st + 36, 0xff, 12);   /* other POVs centered */
    memcpy(MEM + out, st, n < sizeof st ? n : sizeof st);
}
K(GetDeviceState) {   /* (this, cb, data) */
    Dev *d = dev(a[0]);
    inlog(d->acquired ? "GetDeviceState" : "GetDeviceState(not acquired)", d->kind, rd32(c->r[ESP]));
    if (!d->acquired) return DIERR_NOTACQUIRED;
    if (d->kind == DEV_JOY) { static int lg; if (lg++ < 3) LOG("joystick GetDeviceState from %#x size %u", rd32(c->r[ESP]), a[1]); joy_state(d, a[2], a[1]); return COM_OK; }
    if (d->kind == DEV_KEYBOARD) {
        uint32_t n = a[1] < 256 ? a[1] : 256;
        for (uint32_t i = 0; i < n; i++) MEM[a[2] + i] = dik_down[i] ? 0x80 : 0;
    } else {
        int dx = __atomic_exchange_n(&mouse_dx, 0, __ATOMIC_RELAXED);
        int dy = __atomic_exchange_n(&mouse_dy, 0, __ATOMIC_RELAXED);
        int dz = __atomic_exchange_n(&mouse_dz, 0, __ATOMIC_RELAXED);
        memset(MEM + a[2], 0, a[1]);
        wr32(a[2], dx); wr32(a[2] + 4, dy); wr32(a[2] + 8, dz);
        for (int i = 0; i < 3 && 12 + i < (int)a[1]; i++) MEM[a[2] + 12 + i] = mouse_btn[i] ? 0x80 : 0;
    }
    return COM_OK;
}
K(GetDeviceData) {   /* (this, cbObjectData, rgdod, pdwInOut, flags) */
    Dev *d = dev(a[0]);
    inlog(d->acquired ? "GetDeviceData" : "GetDeviceData(not acquired)", d->kind, rd32(c->r[ESP]));
    if (!d->acquired) return DIERR_NOTACQUIRED;
    uint32_t want = rd32(a[3]), got = 0, rc = COM_OK;
    if (d->kind != DEV_KEYBOARD) { wr32(a[3], 0); return COM_OK; }
    uint32_t end = __atomic_load_n(&keyev_count, __ATOMIC_ACQUIRE);
    if (end - d->seen > KEYEV_N) { d->seen = end - KEYEV_N; rc = DI_BUFFEROVERFLOW; }
    uint32_t s = d->seen;
    while (s != end && (a[2] == 0 || got < want)) {
        KeyEv e = keyev[s % KEYEV_N];
        if (a[2]) {
            uint32_t o = a[2] + got * a[1];
            wr32(o, e.dik); wr32(o + 4, e.down ? 0x80 : 0); wr32(o + 8, e.time); wr32(o + 12, e.seq);
        }
        got++; s++;
    }
    if (!(a[4] & 1)) d->seen = s;   /* DIGDD_PEEK leaves the buffer */
    wr32(a[3], got);
    return rc;
}
K(SetDataFormat) {
    Dev *d = dev(a[0]);
    d->data_size = rd32(a[1] + 12);
    TRACE("SetDataFormat kind=%d size=%u objects=%u", d->kind, d->data_size, rd32(a[1] + 16));
    if (d->kind == DEV_JOY) {   /* debug: the game's joystick format */
        uint32_t n = rd32(a[1] + 16), o = rd32(a[1] + 20);
        LOG("joystick data format: %u bytes, %u objects", d->data_size, n);
        for (uint32_t i = 0; i < n && i < 64; i++) {
            uint32_t e = o + 16 * i, g = rd32(e);
            LOG("  obj %u: guid %#x ofs %u type %#x flags %#x", i, g ? rd32(g) : 0, rd32(e + 4), rd32(e + 8), rd32(e + 12));
        }
    }
    return COM_OK;
}
K(SetEventNotification) { return COM_OK; }
K(SetCooperativeLevel) { return COM_OK; }
K(GetDeviceInfo) {
    uint32_t p = a[1];
    Dev *d = dev(a[0]);
    uint32_t sz = rd32(p);
    memset(MEM + p + 4, 0, sz - 4);
    wr32(p + 36, d->kind == DEV_KEYBOARD ? 0x13 : d->kind == DEV_MOUSE ? 0x12 : 0x00010404);
    const char *nm = d->kind == DEV_KEYBOARD ? "Keyboard" : d->kind == DEV_MOUSE ? "Mouse" : "Wireless Controller";
    strcpy((char *)MEM + p + 40, nm);
    strcpy((char *)MEM + p + 300, nm);
    return COM_OK;
}
K(Poll) { return COM_OK; }
K(Initialize_dev) { return COM_OK; }

/* ---- Force feedback bridge (DirectInput Effect -> SDL_RumbleGamepad) ---- */
static uint64_t ff_now_ms(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1000000ull; }

static uint16_t fx_clamp_mag(double v) {
    if (v < 0) v = -v;
    if (v > 1.0) v = 1.0;
    return (uint16_t)(v * 65535.0 + 0.5);
}

static double fx_magnitude(Eff *e, int kind) {
    double m = 0;
    if (kind == 0 && e->cbparams >= 4 && e->params_ofs) {   /* DICONSTANTFORCE.lMagnitude */
        int32_t v = (int32_t)rd32(e->params_ofs);
        m = fabs((double)v) / DI_FFNOMINALMAX;
    } else if (kind == 1 && e->cbparams >= 8 && e->params_ofs) { /* DIRAMPFORCE.lStart,lEnd */
        double a = (double)(int32_t)rd32(e->params_ofs), b = (double)(int32_t)rd32(e->params_ofs + 4);
        m = (fabs(a) + fabs(b)) / (2.0 * DI_FFNOMINALMAX);
    } else if (kind == 2 && e->cbparams >= 8 && e->params_ofs) { /* DIPERIODIC.dwMagnitude,dwPeriod */
        m = (double)rd32(e->params_ofs) / DI_FFNOMINALMAX;
    } else if (kind == 3 && e->cbparams >= 16 && e->params_ofs) { /* DICONDITION coeffs */
        double pos = (double)(int32_t)rd32(e->params_ofs + 8), neg = (double)(int32_t)rd32(e->params_ofs + 12);
        m = (fabs(pos) + fabs(neg)) / (2.0 * DI_FFNOMINALMAX) * 0.6;
    } else {
        m = 0.6;   /* [YELLOW] Custom/unknown type-specific params: use a fixed medium intensity */
    }
    double gain = (e->gain <= DI_FFNOMINALMAX) ? (double)e->gain / DI_FFNOMINALMAX : 1.0;
    return m * gain;
}

static void fx_rumble(Eff *e, uint32_t iterations) {
    if (e->pad >= MAX_PADS || !pads[e->pad]) return;
    int tpl = fx_find(e->guid);
    double m = fx_magnitude(e, FXT[tpl].kind);
    /* [YELLOW] Direction-to-motor mapping: real DInput force feedback is directional (steering resistance),
       while SDL exposes only two rumble motors. Approximate with left/right bias from rglDirection[0]. */
    double bias = (e->dir0 != 0) ? fabs((double)e->dir0) / DI_FFNOMINALMAX : 0.0;
    if (bias > 1.0) bias = 1.0;
    uint16_t lo = fx_clamp_mag(m * (0.65 + 0.35 * bias));
    uint16_t hi = fx_clamp_mag(m * (0.65 + 0.35 * (1.0 - bias)));
    /* [YELLOW] Duration: DInput uses microseconds (0 = infinite); SDL uses milliseconds and caps
       at SDL_MAX_RUMBLE_DURATION_MS. Zero/unknown duration falls back to 250 ms; DIEFFECT dwDuration=0xFFFFFFFF
       (infinite, as used by NFS5) is approximated with a 60 s cap and needs the game
       to refresh/restart the effect for continuous rumble. */
    uint32_t ms = e->duration ? e->duration / 1000 : 250;
    if (iterations == 0) iterations = 1;
    if (iterations > 20) iterations = 20;
    uint64_t total = (uint64_t)ms * iterations;
    if (total > 60000) total = 60000;   /* SDL_MAX_RUMBLE_DURATION_MS = 65535 */
    if (!SDL_RumbleGamepad(pads[e->pad], lo, hi, (uint32_t)total))
        LOG("[FF] SDL_RumbleGamepad failed for pad %d: %s", e->pad, SDL_GetError());
    else
        LOG("[FF] rumble pad=%d effect=%s mag=%.2f dir=%d lo=%u hi=%u ms=%llu",
            e->pad, FXT[tpl].name, m, e->dir0, lo, hi, (unsigned long long)total);
}
static void fx_stop(Eff *e) {
    e->started = false;
    if (e->pad < MAX_PADS && pads[e->pad]) SDL_RumbleGamepad(pads[e->pad], 0, 0, 1);
}
static void fx_stop_all(int pad) {
    for (int i = 0; i < MAX_EFF; i++)
        if (effs[i].used && effs[i].pad == pad) fx_stop(&effs[i]);
}
/* Stop every gamepad's motors on process exit. Cmd+Q / ExitProcess / window close all end in
   exit(); without this the last rumble command (up to 60 s) keeps vibrating after the app is gone. */
static void ff_atexit_stop(void) {
    for (int i = 0; i < MAX_PADS; i++) {
        SDL_Gamepad *g = pads[i];
        if (g) {
            SDL_RumbleGamepad(g, 0, 0, 1);
            LOG("[FF] atexit: stopped rumble on pad %d", i);
        }
    }
    SDL_Delay(20);   /* let the HID output report reach the controller before the process dies */
}
static bool ff_cleanup_registered;

static void fx_read_params(Eff *e, uint32_t p) {
    uint32_t sz = rd32(p), flags = rd32(p + 4);
    e->duration = rd32(p + 8); e->sample_period = rd32(p + 12); e->gain = rd32(p + 16);
    e->trigger = rd32(p + 20); e->repeat = rd32(p + 24); e->caxes = rd32(p + 28);
    e->axes_ofs = rd32(p + 32); e->dir_ofs = rd32(p + 36); e->env_ofs = rd32(p + 40);
    e->cbparams = rd32(p + 44); e->params_ofs = rd32(p + 48); e->start_delay = rd32(p + 52);
    e->dir0 = (e->dir_ofs && e->caxes) ? (int32_t)rd32(e->dir_ofs) : 0;
    LOG("[FF] DIEFFECT size=%u flags=%#x dur=%u gain=%u axes=%u dir=%d cb=%u (of %zu)",
        sz, flags, e->duration, e->gain, e->caxes, e->dir0, e->cbparams, sizeof(Eff));
}

/* ---- IDirectInputEffect (12 methods, stdcall) ---- */
K(Fx_QI) {
    /* [YELLOW] IID_IDirectInputEffect {E4E30E60-625B-11D2-AE93-00A0C910A786}; accept any IID on the
       effect object so an unusual QueryInterface from the game cannot silently disable rumble */
    LOG("[FF] Effect::QueryInterface %08x-%04x-%04x", rd32(a[1]), rd16(a[1] + 4), rd16(a[1] + 6));
    wr32(a[2], a[0]);
    return COM_OK;
}
K(Fx_AddRef) { LOG("[FF] Effect::AddRef"); return ++((Eff *)com_host(a[0]))->refs; }
K(Fx_Release) { Eff *e = com_host(a[0]); LOG("[FF] Effect::Release refs=%d", e->refs); return --e->refs; }
K(Fx_Initialize) { LOG("[FF] Effect::Initialize"); return COM_OK; }
K(Fx_GetGuid) { Eff *e = com_host(a[0]); LOG("[FF] Effect::GetEffectGuid"); memcpy(MEM + a[1], e->guid, 16); return COM_OK; }
K(Fx_GetParams) {
    Eff *e = com_host(a[0]);
    LOG("[FF] Effect::GetParameters flags=%#x", a[2]);
    uint32_t p = a[1];
    memset(MEM + p, 0, 56);
    wr32(p, 56); wr32(p + 8, e->duration); wr32(p + 12, e->sample_period); wr32(p + 16, e->gain);
    wr32(p + 20, e->trigger); wr32(p + 24, e->repeat); wr32(p + 28, e->caxes);
    wr32(p + 44, e->cbparams); wr32(p + 52, e->start_delay);
    return COM_OK;
}
K(Fx_SetParams) {
    Eff *e = com_host(a[0]);
    LOG("[FF] Effect::SetParameters flags=%#x", a[2]);
    if (!a[1]) return DIERR_INVALIDPARAM;
    fx_read_params(e, a[1]);
    return COM_OK;
}
K(Fx_Start) {
    Eff *e = com_host(a[0]);
    LOG("[FF] Effect::Start iter=%u flags=%#x type=%s", a[1], a[2], FXT[fx_find(e->guid)].name);
    if (e->paused) return COM_OK;
    e->started = true; e->started_ms = ff_now_ms();
    fx_rumble(e, a[1]);
    return COM_OK;
}
K(Fx_Stop) { Eff *e = com_host(a[0]); LOG("[FF] Effect::Stop"); fx_stop(e); return COM_OK; }
K(Fx_GetStatus) {
    Eff *e = com_host(a[0]);
    uint32_t st = 0;
    if (e->started) st |= DIEGES_PLAYING;
    st |= DIEGES_EMULATED;   /* [YELLOW] Report emulated so the game knows this is a simplified effect */
    wr32(a[1], st);
    return COM_OK;
}
K(Fx_Unload) { Eff *e = com_host(a[0]); LOG("[FF] Effect::Unload"); fx_stop(e); e->used = false; return COM_OK; }
K(Fx_Download) {
    Eff *e = com_host(a[0]);
    LOG("[FF] Effect::Download type=%s", FXT[fx_find(e->guid)].name);
    return COM_OK;
}
K(Fx_Escape) { LOG("[FF] Effect::Escape"); return DIERR_INVALIDPARAM; }

static void fx_fill_info(uint32_t p, int idx) {
    memset(MEM + p + 4, 0, 292);
    wr32(p, 296);
    memcpy(MEM + p + 4, FXT[idx].g, 16);
    wr32(p + 20, FXT[idx].type);
    wr32(p + 24, 0x0f);   /* [YELLOW] DIEP_* static/dynamic param capability bits: approximated */
    wr32(p + 28, 0x0f);
    wr32(p + 32, 0x01);   /* DIEFF_CARTESIAN coords */
    snprintf((char *)MEM + p + 36, 260, "%s", FXT[idx].name);
}

K(FF_CreateEffect) {   /* (this, pguid, peff, ppEffect, outer) */
    Dev *d = dev(a[0]);
    inlog("CreateEffect", d->kind, rd32(c->r[ESP]));
    if (d->kind != DEV_JOY || !a[1] || !a[2]) return DIERR_INVALIDPARAM;
    int tpl = fx_find(MEM + a[1]);
    int slot = -1;
    for (int i = 0; i < MAX_EFF; i++) if (!effs[i].used) { slot = i; break; }
    if (slot < 0) return E_FAIL_;
    Eff *e = &effs[slot];
    memset(e, 0, sizeof *e);
    e->used = true; e->dev_kind = d->kind; e->pad = d->pad; e->refs = 1;
    e->gain = DI_FFNOMINALMAX;
    memcpy(e->guid, FXT[tpl].g, 16);
    e->obj = com_new(vt_eff, e);
    fx_read_params(e, a[2]);
    LOG("[FF] CreateEffect from %#x type=%s obj=%#x pad=%d flags=%#x", rd32(c->r[ESP]), FXT[tpl].name, e->obj, d->pad, rd32(a[2] + 4));
    wr32(a[3], e->obj);
    /* [YELLOW] DIEP_START inside CreateEffect: the game may start effects directly without calling Start() */
    if (rd32(a[2] + 4) & DIEP_START) fx_rumble(e, 1);
    return COM_OK;
}
K(FF_EnumEffects) {   /* (this, cb, ref, dwEffType) */
    Dev *d = dev(a[0]);
    inlog("EnumEffects", d->kind, rd32(c->r[ESP]));
    LOG("[FF] EnumEffects type=%#x", a[3]);
    if (d->kind != DEV_JOY) return COM_OK;
    uint32_t p = host_alloc(296);
    for (int i = 0; i < (int)(sizeof FXT / sizeof FXT[0]); i++) {
        if (a[3] && !(a[3] & FXT[i].type)) continue;
        fx_fill_info(p, i);
        uint32_t args[2] = {p, a[2]};
        if (!call_guest(c, a[1], 2, args)) break;   /* DIENUM_STOP */
    }
    return COM_OK;
}
K(FF_GetEffectInfo) {   /* (this, pInfo, pguid) */
    Dev *d = dev(a[0]);
    if (d->kind != DEV_JOY || !a[1] || !a[2]) return DIERR_INVALIDPARAM;
    int tpl = fx_find(MEM + a[2]);
    fx_fill_info(a[1], tpl);
    return COM_OK;
}
K(FF_GetForceFeedbackState) {   /* (this, pdwOut) */
    Dev *d = dev(a[0]);
    inlog("GetForceFeedbackState", d->kind, rd32(c->r[ESP]));
    int active = 0;
    for (int i = 0; i < MAX_EFF; i++) if (effs[i].used && effs[i].pad == d->pad && effs[i].started) active++;
    /* [YELLOW] Report POWERON + ACTIVE/EMPTY; the game may also expect DIGFFS_POWEROFF bits */
    wr32(a[1], DIGFFS_POWERON | (active ? DIGFFS_ACTIVE : DIGFFS_EMPTY));
    return COM_OK;
}
K(FF_SendForceFeedbackCommand) {   /* (this, dwFlags) */
    Dev *d = dev(a[0]);
    LOG("[FF] SendForceFeedbackCommand pad=%d flags=%#x", d->pad, a[1]);
    if (a[1] & (DISFFC_RESET | DISFFC_STOPALL)) fx_stop_all(d->pad);
    if (a[1] & 0x10u) for (int i = 0; i < MAX_EFF; i++) if (effs[i].used && effs[i].pad == d->pad) { effs[i].paused = true; fx_stop(&effs[i]); }
    if (a[1] & 0x20u) for (int i = 0; i < MAX_EFF; i++) if (effs[i].used && effs[i].pad == d->pad) effs[i].paused = false;
    return COM_OK;
}
K(FF_EnumCreatedEffectObjects) {   /* (this, cb, ref, flags) */
    Dev *d = dev(a[0]);
    LOG("[FF] EnumCreatedEffectObjects flags=%#x", a[3]);
    for (int i = 0; i < MAX_EFF; i++) {
        if (!effs[i].used || effs[i].pad != d->pad) continue;
        uint32_t args[2] = {effs[i].obj, a[2]};
        if (!call_guest(c, a[1], 2, args)) break;
    }
    return COM_OK;
}
K(FF_Escape) { return DIERR_INVALIDPARAM; }
K(FF_SendDeviceData) { return COM_OK; }

/* DirectInput 5 IDirectInputEffect vtable: 13 methods, exact order from dinput.h */
static const ComM FXM[] = {
    {"QueryInterface", Fx_QI, 3}, {"AddRef", Fx_AddRef, 1}, {"Release", Fx_Release, 1},
    {"Initialize", Fx_Initialize, 4}, {"GetEffectGuid", Fx_GetGuid, 2},
    {"GetParameters", Fx_GetParams, 3}, {"SetParameters", Fx_SetParams, 3},
    {"Start", Fx_Start, 3}, {"Stop", Fx_Stop, 1}, {"GetEffectStatus", Fx_GetStatus, 2},
    {"Download", Fx_Download, 1}, {"Unload", Fx_Unload, 1}, {"Escape", Fx_Escape, 2},
};

static const ComM DI[] = {
    {"QueryInterface", QI_di, 3}, {"AddRef", AddRef, 1}, {"Release", Release, 1}, {"CreateDevice", CreateDevice, 4},
    {"EnumDevices", EnumDevices, 5}, {"GetDeviceStatus", GetDeviceStatus, 2}, {"RunControlPanel", NULL, 3},
    {"Initialize", Initialize_di, 3},
};
static const ComM DEVM[] = {
    {"QueryInterface", QI_dev, 3}, {"AddRef", AddRef, 1}, {"Release", Release, 1},
    {"GetCapabilities", GetCapabilities, 2}, {"EnumObjects", EnumObjects, 4}, {"GetProperty", GetProperty, 3},
    {"SetProperty", SetProperty, 3}, {"Acquire", Acquire, 1}, {"Unacquire", Unacquire, 1},
    {"GetDeviceState", GetDeviceState, 3}, {"GetDeviceData", GetDeviceData, 5}, {"SetDataFormat", SetDataFormat, 2},
    {"SetEventNotification", SetEventNotification, 2}, {"SetCooperativeLevel", SetCooperativeLevel, 3},
    {"GetObjectInfo", GetObjectInfo, 4}, {"GetDeviceInfo", GetDeviceInfo, 2}, {"RunControlPanel", NULL, 3},
    {"Initialize", Initialize_dev, 4}, {"CreateEffect", FF_CreateEffect, 5}, {"EnumEffects", FF_EnumEffects, 4},
    {"GetEffectInfo", FF_GetEffectInfo, 3}, {"GetForceFeedbackState", FF_GetForceFeedbackState, 2},
    {"SendForceFeedbackCommand", FF_SendForceFeedbackCommand, 2},
    {"EnumCreatedEffectObjects", FF_EnumCreatedEffectObjects, 4}, {"Escape", FF_Escape, 2},
    {"Poll", Poll, 1}, {"SendDeviceData", FF_SendDeviceData, 5},
};

K(DirectInputCreateA) {   /* (hinst, version, lplpDI, outer) */
    if (!vt_di) {
        vt_di = com_vtbl("IDirectInputA", DI, 8);
        vt_dev = com_vtbl("IDirectInputDevice2A", DEVM, 27);
        vt_eff = com_vtbl("IDirectInputEffect", FXM, 13);
        if (!ff_cleanup_registered) { atexit(ff_atexit_stop); ff_cleanup_registered = true; }
    }
    TRACE("DirectInputCreateA version %#x", a[1]);
    wr32(a[2], com_new(vt_di, NULL));
    return COM_OK;
}
static const Import T[] = {{"dinput", "DirectInputCreateA", DirectInputCreateA, 4, false}};
void dinput_init(void) { register_imports(T, 1); }
