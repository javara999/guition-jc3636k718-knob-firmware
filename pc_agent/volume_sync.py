"""Read and control Windows' current default playback endpoint (Core Audio).

No extra dependencies. Create and release COM interfaces on the HID worker
thread, querying the endpoint each time so default device changes are followed.
"""
import contextlib
import ctypes as C
import uuid
from ctypes import wintypes as W


class GUID(C.Structure):
    _fields_ = [("Data1", C.c_uint32), ("Data2", C.c_uint16),
                ("Data3", C.c_uint16), ("Data4", C.c_ubyte * 8)]

    @classmethod
    def parse(cls, text):
        return cls.from_buffer_copy(uuid.UUID(text).bytes_le)


CLSID_ENUMERATOR = GUID.parse("BCDE0395-E52F-467C-8E3D-C4579291692E")
IID_ENUMERATOR = GUID.parse("A95664D2-9614-4F35-A746-DE8DB63617E6")
IID_ENDPOINT_VOLUME = GUID.parse("5CDF2C82-841E-4546-9722-0CF74078229A")
HRESULT = C.c_long
# WinDLL returns raw HRESULT (rather than auto-raising), so S_FALSE is handled.
raw_ole32 = C.WinDLL("ole32")
raw_ole32.CoInitializeEx.argtypes = [C.c_void_p, C.c_ulong]
raw_ole32.CoInitializeEx.restype = HRESULT
raw_ole32.CoUninitialize.argtypes = []
raw_ole32.CoUninitialize.restype = None
raw_ole32.CoCreateInstance.argtypes = [C.POINTER(GUID), C.c_void_p, C.c_ulong,
                                      C.POINTER(GUID), C.POINTER(C.c_void_p)]
raw_ole32.CoCreateInstance.restype = HRESULT


def _check(hr):
    if hr < 0:
        raise OSError(f"Core Audio HRESULT 0x{hr & 0xffffffff:08x}")


def _method(obj, index, result, *argtypes):
    if not obj.value:
        raise OSError("Core Audio interface unavailable")
    table = C.cast(obj, C.POINTER(C.POINTER(C.c_void_p))).contents
    return C.WINFUNCTYPE(result, C.c_void_p, *argtypes)(table[index])


def _release(obj):
    if obj.value:
        _method(obj, 2, C.c_ulong)(obj)


@contextlib.contextmanager
def default_endpoint_volume():
    """Resolve the current eConsole playback endpoint once for each operation."""
    enumerator, device, endpoint = C.c_void_p(), C.c_void_p(), C.c_void_p()
    hr = raw_ole32.CoInitializeEx(None, 0)  # MTA; the HID worker owns this thread
    own_init = hr >= 0
    if not own_init and (hr & 0xffffffff) != 0x80010106:
        _check(hr)
    try:
        _check(raw_ole32.CoCreateInstance(C.byref(CLSID_ENUMERATOR), None, 1,
                                          C.byref(IID_ENUMERATOR), C.byref(enumerator)))
        # IMMDeviceEnumerator::GetDefaultAudioEndpoint(eRender, eConsole).
        _check(_method(enumerator, 4, HRESULT, C.c_int, C.c_int,
                       C.POINTER(C.c_void_p))(enumerator, 0, 0, C.byref(device)))
        # IMMDevice::Activate(IAudioEndpointVolume, CLSCTX_ALL, NULL).
        _check(_method(device, 3, HRESULT, C.POINTER(GUID), C.c_ulong, C.c_void_p,
                       C.POINTER(C.c_void_p))(device, C.byref(IID_ENDPOINT_VOLUME),
                                              23, None, C.byref(endpoint)))
        yield endpoint
    finally:
        _release(endpoint)
        _release(device)
        _release(enumerator)
        if own_init:
            raw_ole32.CoUninitialize()


@contextlib.contextmanager
def named_endpoint_volume(endpoint_id):
    """Open one specifically identified playback endpoint, without changing Windows defaults."""
    if not isinstance(endpoint_id, str) or not endpoint_id:
        raise ValueError("Invalid playback endpoint ID")
    enumerator, device, endpoint = C.c_void_p(), C.c_void_p(), C.c_void_p()
    hr = raw_ole32.CoInitializeEx(None, 0)
    own_init = hr >= 0
    if not own_init and (hr & 0xffffffff) != 0x80010106:
        _check(hr)
    try:
        _check(raw_ole32.CoCreateInstance(C.byref(CLSID_ENUMERATOR), None, 1,
                                          C.byref(IID_ENUMERATOR), C.byref(enumerator)))
        # IMMDeviceEnumerator::GetDevice (not GetDefaultAudioEndpoint).
        _check(_method(enumerator, 5, HRESULT, C.c_wchar_p, C.POINTER(C.c_void_p))(
            enumerator, endpoint_id, C.byref(device)))
        _check(_method(device, 3, HRESULT, C.POINTER(GUID), C.c_ulong, C.c_void_p,
                       C.POINTER(C.c_void_p))(device, C.byref(IID_ENDPOINT_VOLUME),
                                              23, None, C.byref(endpoint)))
        yield endpoint
    finally:
        _release(endpoint)
        _release(device)
        _release(enumerator)
        if own_init:
            raw_ole32.CoUninitialize()


def _read_endpoint(endpoint):
    scalar, muted = C.c_float(), W.BOOL()
    _check(_method(endpoint, 9, HRESULT, C.POINTER(C.c_float))(endpoint, C.byref(scalar)))
    _check(_method(endpoint, 15, HRESULT, C.POINTER(W.BOOL))(endpoint, C.byref(muted)))
    return scalar.value, bool(muted.value)


def _display_state(scalar, muted):
    return max(0, min(100, int(scalar * 100 + 0.5))), muted


def prepare_safe_output(endpoint_id, ceiling_percent, mute=False):
    """Lower ONLY the specified endpoint before routing to it; never raise level or unmute.

    Verify the setting took effect. A failed USB audio request must stop the route
    switch rather than risking the previous 100% device volume.
    """
    if not isinstance(ceiling_percent, (int, float)) or not 0 <= ceiling_percent <= 100:
        raise ValueError("Invalid safe volume limit")
    ceiling = ceiling_percent / 100.0
    with named_endpoint_volume(endpoint_id) as endpoint:
        prior, prior_mute = _read_endpoint(endpoint)
        if prior > ceiling:
            _check(_method(endpoint, 7, HRESULT, C.c_float, C.POINTER(GUID))(
                endpoint, ceiling, None))
        if mute and not prior_mute:
            _check(_method(endpoint, 14, HRESULT, W.BOOL, C.POINTER(GUID))(
                endpoint, True, None))
        actual, actual_mute = _read_endpoint(endpoint)
        if actual > ceiling + 0.005 or (mute and not actual_mute):
            raise OSError("Unsafe playback volume: audio endpoint did not accept safe level")
        return _display_state(prior, prior_mute), _display_state(actual, actual_mute)


def read_volume():
    """Return (0..100, muted) for the same endpoint used for adjustment."""
    with default_endpoint_volume() as endpoint:
        return _display_state(*_read_endpoint(endpoint))


def step_volume(steps):
    """One detent = two percentage points on the current default output."""
    if not isinstance(steps, int) or not 1 <= abs(steps) <= 10:
        raise ValueError("Invalid volume step")
    with default_endpoint_volume() as endpoint:
        scalar, muted = _read_endpoint(endpoint)
        target = max(0., min(1., scalar + steps * .02))
        if abs(target - scalar) > 1e-6:
            # IAudioEndpointVolume::SetMasterVolumeLevelScalar, index 7.
            _check(_method(endpoint, 7, HRESULT, C.c_float, C.POINTER(GUID))(
                endpoint, target, None))
        return _display_state(*_read_endpoint(endpoint))


def toggle_mute():
    with default_endpoint_volume() as endpoint:
        _, muted = _read_endpoint(endpoint)
        # IAudioEndpointVolume::SetMute, index 14.
        _check(_method(endpoint, 14, HRESULT, W.BOOL, C.POINTER(GUID))(
            endpoint, not muted, None))
        return _display_state(*_read_endpoint(endpoint))


if __name__ == "__main__":
    print(read_volume())

