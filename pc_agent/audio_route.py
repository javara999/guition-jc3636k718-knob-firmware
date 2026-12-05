"""Windows render endpoint selection for the Desk Knob (no driver or elevation).

Core Audio enumerates active render endpoints. IPolicyConfig is an undocumented
Windows COM interface; use only SetDefaultEndpoint for console/multimedia.
Never change a communication endpoint, an input device, or an app-specific route.
"""
import contextlib
import ctypes as C
import json
import os
from pathlib import Path
import time

from volume_sync import GUID, HRESULT, raw_ole32, _check, _method, _release, CLSID_ENUMERATOR, IID_ENUMERATOR

CLSID_POLICY = GUID.parse("870AF99C-171D-4F9E-AF0D-E63DF40C2BC9")
IID_POLICY = GUID.parse("F8679F50-850A-41CF-9C72-430F290290C8")
KNOB_NAME = "Desk Knob Audio"
ROLES = (0, 1)  # eConsole, eMultimedia; leave eCommunications alone
UNAVAILABLE, PC, KNOB, ERROR = range(4)


class PROPERTYKEY(C.Structure):
    _fields_ = [("fmtid", GUID), ("pid", C.c_uint32)]


class PROPVARIANT(C.Structure):
    _fields_ = [("vt", C.c_uint16), ("reserved", C.c_uint16 * 3),
                ("value", C.c_void_p * 2)]


FRIENDLY = PROPERTYKEY(GUID.parse("A45C254E-DF1C-4EFD-8020-67D146A850E0"), 14)
ADAPTER = PROPERTYKEY(GUID.parse("026E516E-B814-414B-83CD-856D6FEF4822"), 2)
# PKEY_DeviceInterface_FriendlyName: {026e516e-b814-414b-83cd-856d6fef4822}, 2
raw_ole32.CoTaskMemFree.argtypes = [C.c_void_p]
raw_ole32.CoTaskMemFree.restype = None
raw_ole32.PropVariantClear.argtypes = [C.POINTER(PROPVARIANT)]
raw_ole32.PropVariantClear.restype = HRESULT


@contextlib.contextmanager
def com():
    hr = raw_ole32.CoInitializeEx(None, 0)
    own = hr >= 0
    if not own and (hr & 0xffffffff) != 0x80010106:
        _check(hr)
    try:
        yield
    finally:
        if own:
            raw_ole32.CoUninitialize()


@contextlib.contextmanager
def instance(clsid, iid):
    obj = C.c_void_p()
    _check(raw_ole32.CoCreateInstance(C.byref(clsid), None, 1, C.byref(iid), C.byref(obj)))
    try:
        yield obj
    finally:
        _release(obj)


def device_id(device):
    value = C.c_void_p()
    _check(_method(device, 5, HRESULT, C.POINTER(C.c_void_p))(device, C.byref(value)))
    try:
        return C.wstring_at(value)
    finally:
        raw_ole32.CoTaskMemFree(value)


def device_name(device):
    store = C.c_void_p()
    _check(_method(device, 4, HRESULT, C.c_ulong, C.POINTER(C.c_void_p))(device, 0, C.byref(store)))
    try:
        values = []
        for key in (FRIENDLY, ADAPTER):
            val = PROPVARIANT()
            try:
                _check(_method(store, 5, HRESULT, C.POINTER(PROPERTYKEY), C.POINTER(PROPVARIANT))(
                    store, C.byref(key), C.byref(val)))
                values.append(C.wstring_at(val.value[0]) if val.vt == 31 and val.value[0] else "")
            except OSError:
                values.append("")
            finally:
                raw_ole32.PropVariantClear(C.byref(val))
        return tuple(values)
    finally:
        _release(store)


def defaults(enumerator):
    ids = []
    for role in ROLES:
        dev = C.c_void_p()
        try:
            _check(_method(enumerator, 4, HRESULT, C.c_int, C.c_int, C.POINTER(C.c_void_p))(
                enumerator, 0, role, C.byref(dev)))
            ids.append(device_id(dev))
        except OSError:
            ids.append(None)
        finally:
            _release(dev)
    return tuple(ids)


def snapshot():
    active = {}
    with com(), instance(CLSID_ENUMERATOR, IID_ENUMERATOR) as enumerator:
        coll = C.c_void_p()
        _check(_method(enumerator, 3, HRESULT, C.c_int, C.c_ulong, C.POINTER(C.c_void_p))(
            enumerator, 0, 1, C.byref(coll)))
        try:
            n = C.c_uint()
            _check(_method(coll, 3, HRESULT, C.POINTER(C.c_uint))(coll, C.byref(n)))
            for i in range(n.value):
                dev = C.c_void_p()
                _check(_method(coll, 4, HRESULT, C.c_uint, C.POINTER(C.c_void_p))(coll, i, C.byref(dev)))
                try:
                    active[device_id(dev)] = device_name(dev)
                finally:
                    _release(dev)
        finally:
            _release(coll)
        return defaults(enumerator), active


def knob_ids(active):
    expected = KNOB_NAME.casefold()
    return [key for key, (name, adapter) in active.items()
            if adapter.strip().casefold() == expected
            or name.strip().casefold() == expected
            or name.strip().casefold().endswith("(" + expected + ")")]


def change_defaults(before, after, active):
    if any(not device or device not in active for device in after):
        raise OSError("Requested previous playback device is no longer active")
    with com(), instance(CLSID_POLICY, IID_POLICY) as policy, instance(CLSID_ENUMERATOR, IID_ENUMERATOR) as enumerator:
        set_default = _method(policy, 13, HRESULT, C.c_wchar_p, C.c_int)
        changed = []
        try:
            for role, old, new in zip(ROLES, before, after):
                if old != new:
                    _check(set_default(policy, new, role))
                    changed.append((role, old))
            # Do not display success until Windows confirms both roles.
            for _ in range(8):
                if defaults(enumerator) == after:
                    return
                time.sleep(.08)
            raise OSError("Default endpoint change not confirmed")
        except OSError:
            for role, old in reversed(changed):
                if old in active:
                    try:
                        _check(set_default(policy, old, role))
                    except OSError as exc:
                        print(f"[route] rollback failed: {exc}", flush=True)
            raise


class AudioRouter:
    def __init__(self, path=None):
        self.path = Path(path or (Path(os.environ.get("LOCALAPPDATA", str(Path.home())))
                                 / "desk_agent" / "audio-route.json"))
        self.previous = (None, None)
        self.error_until = 0
        try:
            saved = json.loads(self.path.read_text(encoding="utf-8"))["previous"]
            if len(saved) == 2 and all(isinstance(x, str) for x in saved):
                self.previous = tuple(saved)
        except (OSError, ValueError, KeyError, TypeError):
            pass

    def _remember(self, devices):
        if self.previous == devices:
            return
        self.path.parent.mkdir(parents=True, exist_ok=True)
        tmp = self.path.with_suffix(".tmp")
        tmp.write_text(json.dumps({"previous": list(devices)}), encoding="utf-8")
        os.replace(tmp, self.path)
        self.previous = devices

    def status(self, usb=True):
        before, active = snapshot()
        targets = knob_ids(active)
        # Keep last normal output even when the knob is initially absent.
        if all(x in active and x not in targets for x in before):
            self._remember(before)
        if not usb or len(targets) != 1:
            return UNAVAILABLE
        if time.monotonic() < self.error_until:
            return ERROR
        return KNOB if before[0] == targets[0] else PC

    def toggle(self, usb=True):
        self.error_until = 0
        try:
            before, active = snapshot()
            targets = knob_ids(active)
            if not usb or len(targets) != 1:
                raise OSError("Desk Knob Audio is not a unique active USB playback endpoint")
            target = targets[0]
            if before[0] == target:
                after = tuple(self.previous[i] if old == target else old for i, old in enumerate(before))
                if any(x == target or x not in active for x in after):
                    raise OSError("Previous playback endpoint unavailable; select it in Windows first")
            else:
                if all(x in active and x != target for x in before):
                    self._remember(before)
                elif before[0] in active and before[0] != target:
                    old = tuple(x if x in active and x != target else self.previous[i] for i, x in enumerate(before))
                    if not all(x in active and x != target for x in old):
                        raise OSError("Cannot preserve previous playback endpoints")
                    self._remember(old)
                else:
                    raise OSError("Current playback endpoint unavailable")
                after = (target, target)
            change_defaults(before, after, active)
            print(f"[route] selected {'knob' if after[0] == target else 'previous playback'}", flush=True)
            return KNOB if after[0] == target else PC
        except (OSError, ValueError) as exc:
            print(f"[route] {exc}", flush=True)
            self.error_until = time.monotonic() + 3
            return ERROR


if __name__ == "__main__":
    # Read-only diagnostics; never switch outputs on startup.
    current, active = snapshot()
    for key, names in active.items():
        print("DEFAULT" if key in current else "       ", names, key)
    print("Knob endpoint count:", len(knob_ids(active)))
    with com(), instance(CLSID_POLICY, IID_POLICY):
        print("PolicyConfig available (no changes)")
