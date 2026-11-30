#!/usr/bin/env python3
"""Read and decode a USB device's full-speed descriptor without a USB 1.1 hub.

A high-speed capable device must answer GET_DESCRIPTOR(OTHER_SPEED_CONFIGURATION,
type 7) with the configuration it would present at the other speed. While the
GT-1000 runs at high speed, this shows what Nexfoot's full-speed USB1 host would
see: whether an audio alternate setting exists and its channels/rate/packet size.

  # live, macOS/Linux (pip install pyusb; brew install libusb)
  python3 tools/usb_other_speed.py --vid 0x0582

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


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--vid", type=lambda v: int(v, 0), default=0x0582)
    parser.add_argument("--pid", type=lambda v: int(v, 0))
    parser.add_argument("--hex", help="decode this descriptor hex dump instead of reading a device")
    args = parser.parse_args()
    if args.hex:
        print("\n".join(decode(bytes.fromhex(args.hex.replace(",", " ")))))
    else:
        read_live(args.vid, args.pid)


if __name__ == "__main__":
    main()
