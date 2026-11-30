#!/usr/bin/env python3
"""Read and decode a USB device's full-speed descriptor without a USB 1.1 hub.

A high-speed capable device must answer GET_DESCRIPTOR(OTHER_SPEED_CONFIGURATION,
type 7) with the configuration it would present at the other speed. While the
GT-1000 runs at high speed, this shows what Nexfoot's full-speed USB1 host would
see: whether an audio alternate setting exists and its channels/rate/packet size.

  # live, macOS/Linux (pip install pyusb; brew install libusb)
  python3 tools/usb_other_speed.py --vid 0x0582

  # live, Windows: asks the hub driver directly, no extra driver needed
  py -3 tools\\usb_other_speed.py --vid 0x0582

  # decode a hex dump captured elsewhere (e.g. Android controlTransfer output)
  python3 tools/usb_other_speed.py --hex "09 07 bc 00 04 01 00 c0 00 ..."
"""
import argparse
import struct
import sys

DT_CONFIG, DT_INTERFACE, DT_ENDPOINT = 2, 4, 5
DT_QUALIFIER, DT_OTHER_SPEED = 6, 7
XFER = {0: "control", 1: "iso", 2: "bulk", 3: "interrupt"}


def decode(raw: bytes) -> list[str]:
    out = []
    if len(raw) < 9 or raw[1] not in (DT_CONFIG, DT_OTHER_SPEED):
        return [f"not a configuration descriptor: {raw[:9].hex(' ')}"]
    total = struct.unpack_from("<H", raw, 2)[0]
    kind = "OTHER_SPEED_CONFIGURATION" if raw[1] == DT_OTHER_SPEED else "CONFIGURATION"
    out.append(f"{kind}: wTotalLength={total} interfaces={raw[4]} (got {len(raw)} bytes)")
    pos = 0
    while pos + 2 <= len(raw):
        length, dtype = raw[pos], raw[pos + 1]
        if length < 2 or pos + length > len(raw):
            out.append(f"  malformed descriptor at {pos}")
            break
        d = raw[pos:pos + length]
        if dtype == DT_INTERFACE and length >= 9:
            out.append(f"  IF {d[2]} alt {d[3]}: class {d[5]:02x}/{d[6]:02x} endpoints={d[4]}")
        elif dtype == DT_ENDPOINT and length >= 7:
            maxp = struct.unpack_from("<H", d, 4)[0]
            direction = "IN" if d[2] & 0x80 else "OUT"
            out.append(f"    EP {d[2]:02x} {direction} {XFER[d[3] & 3]} "
                       f"maxPacket={maxp & 0x7ff} x{((maxp >> 11) & 3) + 1} interval={d[6]}")
        elif dtype == 0x24 and length >= 8 and d[2] == 0x02 and d[3] == 0x01:
            # Format type I: channels, subframe size, bits, discrete rates
            rates = [d[8 + 3 * i] | d[9 + 3 * i] << 8 | d[10 + 3 * i] << 16
                     for i in range(d[7]) if 10 + 3 * i < length]
            out.append(f"    FORMAT: {d[4]} ch, {d[5]} bytes/sample, {d[6]} bits, rates={rates}")
        elif dtype == 0x24 and length >= 7 and d[2] == 0x01:
            out.append(f"    AS_GENERAL: wFormatTag=0x{struct.unpack_from('<H', d, 5)[0]:04x}")
        pos += length
    return out


def read_live(vid: int, pid: int | None) -> None:
    import usb.core  # pyusb

    kwargs = {"idVendor": vid}
    if pid is not None:
        kwargs["idProduct"] = pid
    dev = usb.core.find(**kwargs)
    if dev is None:
        sys.exit(f"no device with VID 0x{vid:04x}")
    print(f"device {dev.idVendor:04x}:{dev.idProduct:04x} speed code={dev.speed} "
          "(3=high, 2=full)")
    for dtype, name in ((DT_QUALIFIER, "DEVICE_QUALIFIER"), (DT_OTHER_SPEED, None),
                        (DT_CONFIG, None)):
        try:
            # Standard GET_DESCRIPTOR on the default pipe; needs no interface claim.
            head = bytes(dev.ctrl_transfer(0x80, 6, dtype << 8, 0, 9))
            if name:
                print(f"{name}: {head.hex(' ')}")
                continue
            total = struct.unpack_from("<H", head, 2)[0]
            raw = bytes(dev.ctrl_transfer(0x80, 6, dtype << 8, 0, total))
            print(raw.hex(" "))
            print("\n".join(decode(raw)))
        except Exception as error:  # STALL means the device does not provide it
            print(f"descriptor type {dtype}: {error}")


def read_windows(vid: int, pid: int | None) -> None:
    """Ask the USB hub driver to send GET_DESCRIPTOR; no WinUSB/libusb driver needed."""
    import ctypes
    from ctypes import wintypes

    setupapi = ctypes.WinDLL("setupapi", use_last_error=True)
    kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)

    class GUID(ctypes.Structure):
        _fields_ = [("d1", ctypes.c_uint32), ("d2", ctypes.c_uint16),
                    ("d3", ctypes.c_uint16), ("d4", ctypes.c_ubyte * 8)]

    class SP_DEVICE_INTERFACE_DATA(ctypes.Structure):
        _fields_ = [("cbSize", wintypes.DWORD), ("guid", GUID),
                    ("flags", wintypes.DWORD), ("reserved", ctypes.c_void_p)]

    hub_guid = GUID(0xF18A0E88, 0xC30C, 0x11D0,
                    (ctypes.c_ubyte * 8)(0x88, 0x15, 0x00, 0xA0, 0xC9, 0x06, 0xBE, 0xD8))
    setupapi.SetupDiGetClassDevsW.restype = ctypes.c_void_p
    setupapi.SetupDiGetClassDevsW.argtypes = [ctypes.POINTER(GUID), ctypes.c_wchar_p,
                                              ctypes.c_void_p, wintypes.DWORD]
    setupapi.SetupDiEnumDeviceInterfaces.argtypes = [
        ctypes.c_void_p, ctypes.c_void_p, ctypes.POINTER(GUID), wintypes.DWORD,
        ctypes.POINTER(SP_DEVICE_INTERFACE_DATA)]
    setupapi.SetupDiGetDeviceInterfaceDetailW.argtypes = [
        ctypes.c_void_p, ctypes.POINTER(SP_DEVICE_INTERFACE_DATA), ctypes.c_void_p,
        wintypes.DWORD, ctypes.POINTER(wintypes.DWORD), ctypes.c_void_p]
    setupapi.SetupDiDestroyDeviceInfoList.argtypes = [ctypes.c_void_p]
    kernel32.CreateFileW.restype = wintypes.HANDLE
    kernel32.CreateFileW.argtypes = [wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD,
                                     ctypes.c_void_p, wintypes.DWORD, wintypes.DWORD,
                                     wintypes.HANDLE]
    kernel32.DeviceIoControl.argtypes = [wintypes.HANDLE, wintypes.DWORD, ctypes.c_void_p,
                                         wintypes.DWORD, ctypes.c_void_p, wintypes.DWORD,
                                         ctypes.POINTER(wintypes.DWORD), ctypes.c_void_p]
    kernel32.CloseHandle.argtypes = [wintypes.HANDLE]

    hubs = []
    info = setupapi.SetupDiGetClassDevsW(ctypes.byref(hub_guid), None, None, 0x12)
    index = 0
    while True:
        data = SP_DEVICE_INTERFACE_DATA(cbSize=ctypes.sizeof(SP_DEVICE_INTERFACE_DATA))
        if not setupapi.SetupDiEnumDeviceInterfaces(info, None, ctypes.byref(hub_guid),
                                                    index, ctypes.byref(data)):
            break
        index += 1
        needed = wintypes.DWORD()
        setupapi.SetupDiGetDeviceInterfaceDetailW(info, ctypes.byref(data), None, 0,
                                                  ctypes.byref(needed), None)
        buf = ctypes.create_string_buffer(needed.value)
        ctypes.memmove(buf, ctypes.byref(wintypes.DWORD(8 if ctypes.sizeof(ctypes.c_void_p) == 8 else 6)), 4)
        if setupapi.SetupDiGetDeviceInterfaceDetailW(info, ctypes.byref(data), buf, needed,
                                                     None, None):
            hubs.append(ctypes.wstring_at(ctypes.addressof(buf) + 4))
    setupapi.SetupDiDestroyDeviceInfoList(info)

    def ioctl(handle, code, inbuf: bytes, outlen: int) -> bytes | None:
        buf = ctypes.create_string_buffer(inbuf, max(outlen, len(inbuf)))
        got = wintypes.DWORD()
        if not kernel32.DeviceIoControl(handle, code, buf, len(inbuf), buf, len(buf),
                                        ctypes.byref(got), None):
            return None
        return buf.raw[:got.value]

    speeds = {0: "low", 1: "full", 2: "high", 3: "super"}
    found = False
    for path in hubs:
        handle = kernel32.CreateFileW(path, 0x40000000, 0x2, None, 3, 0, None)
        if handle in (None, wintypes.HANDLE(-1).value):
            continue
        try:
            for port in range(1, 33):
                conn = ioctl(handle, 0x220448, struct.pack("<I", port) + bytes(36), 512)
                if not conn or len(conn) < 35 or struct.unpack_from("<i", conn, 31)[0] != 1:
                    continue
                dev_vid, dev_pid = struct.unpack_from("<HH", conn, 4 + 8)
                if dev_vid != vid or (pid is not None and dev_pid != pid):
                    continue
                found = True
                print(f"device {dev_vid:04x}:{dev_pid:04x} port {port} "
                      f"speed={speeds.get(conn[23], conn[23])}")
                print("DEVICE: " + conn[4:22].hex(" "))

                def get(dtype: int, length: int) -> bytes | None:
                    req = struct.pack("<IBBHHH", port, 0x80, 6, dtype << 8, 0, length)
                    out = ioctl(handle, 0x220410, req + bytes(length), 12 + length)
                    return out[12:] if out else None

                qual = get(DT_QUALIFIER, 10)
                print("DEVICE_QUALIFIER: " + (qual.hex(" ") if qual else
                                              f"error {ctypes.get_last_error()}"))
                for dtype in (DT_OTHER_SPEED, DT_CONFIG):
                    head = get(dtype, 9)
                    if not head or len(head) < 4:
                        print(f"descriptor type {dtype}: error {ctypes.get_last_error()}")
                        continue
                    raw = get(dtype, struct.unpack_from("<H", head, 2)[0]) or head
                    print(raw.hex(" "))
                    print("\n".join(decode(raw)))
        finally:
            kernel32.CloseHandle(handle)
    if not found:
        sys.exit(f"no device with VID 0x{vid:04x} on {len(hubs)} hubs")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--vid", type=lambda v: int(v, 0), default=0x0582)
    parser.add_argument("--pid", type=lambda v: int(v, 0))
    parser.add_argument("--hex", help="decode this descriptor hex dump instead of reading a device")
    args = parser.parse_args()
    if args.hex:
        print("\n".join(decode(bytes.fromhex(args.hex.replace(",", " ")))))
    elif sys.platform == "win32":
        read_windows(args.vid, args.pid)
    else:
        read_live(args.vid, args.pid)


if __name__ == "__main__":
    main()
