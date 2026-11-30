#!/usr/bin/env python3
"""Read the descriptors of the device on Nexfoot's USB1 (full-speed) host port.

Needs a firmware built with `python tools/nexfoot.py build --usb1-diag` and
`pip install mido python-rtmidi`. Connect the device (e.g. GT-1000) to the
Nexfoot USB-A port and Nexfoot to the computer over USB, then run:

  python3 tools/nexfoot_usb1_diag.py            # auto-select the Nexfoot port
  python3 tools/nexfoot_usb1_diag.py --list
  python3 tools/nexfoot_usb1_diag.py --port "Nexfoot"
"""
import argparse
import sys
import time

from usb_other_speed import decode

CMD_GET_USB_HOST_STATE = 0x28
CMD_GET_USB_HOST_DESC = 0x2D
STAGES = {0: "not started", 1: "device descriptor #1", 2: "set address",
          3: "device descriptor #2", 4: "config header", 5: "full config",
          6: "set configuration", 7: "parsed"}
STATUS = {0: "OK", 1: "BAD_CHECKSUM", 2: "BAD_LENGTH", 3: "BAD_VALUE",
          4: "UNSUPPORTED (not a --usb1-diag build)", 5: "BUSY"}


def checksum(data):
    return (0x80 - (sum(b & 0x7F for b in data) & 0x7F)) & 0x7F


def u14(lo, hi):
    return (lo & 0x7F) | ((hi & 0x7F) << 7)


class NanoBridge:
    def __init__(self, port_hint):
        import mido

        self.mido = mido
        outs, ins = mido.get_output_names(), mido.get_input_names()
        out_name = self._pick(outs, port_hint)
        in_name = self._pick(ins, port_hint)
        if not out_name or not in_name:
            sys.exit(f"Nexfoot MIDI port not found.\n outputs: {outs}\n inputs: {ins}")
        print(f"using output '{out_name}', input '{in_name}'")
        self.out = mido.open_output(out_name)
        self.inp = mido.open_input(in_name)
        self.seq = 0

    @staticmethod
    def _pick(names, hint):
        hint = (hint or "").lower()
        if hint:
            matches = [n for n in names if hint in n.lower()]
        else:
            matches = [n for n in names if "nexfoot" in n.lower() or "md400" in n.lower()]
        return matches[0] if matches else None

    def request(self, command, payload=(), timeout=1.0):
        self.seq = self.seq % 0x7F + 1
        body = [0x01, command, self.seq] + list(payload)
        self.out.send(self.mido.Message("sysex", data=[0x7D, 0x4E, 0x42] + body + [checksum(body)]))
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            msg = self.inp.poll()
            if msg is None:
                time.sleep(0.005)
                continue
            if msg.type != "sysex":
                continue
            data = list(msg.data)
            if data[:3] != [0x7D, 0x4E, 0x42] or len(data) < 8:
                continue
            if data[4] != command or data[5] != self.seq:
                continue
            if checksum(data[3:-1]) != data[-1]:
                raise RuntimeError("reply checksum error")
            status = data[6]
            if status:
                raise RuntimeError(f"command {command:02x}: {STATUS.get(status, status)}")
            return data[7:-1]
        raise TimeoutError(f"no reply to command {command:02x}")


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--port", help="substring of the Nexfoot MIDI port name")
    parser.add_argument("--list", action="store_true", help="list MIDI ports and exit")
    args = parser.parse_args()
    try:
        import mido  # noqa: F401
    except ImportError:
        sys.exit("needs: pip install mido python-rtmidi")
    if args.list:
        print("outputs:", mido.get_output_names())
        print("inputs: ", mido.get_input_names())
        return

    nb = NanoBridge(args.port)
    state = nb.request(CMD_GET_USB_HOST_STATE)
    print(f"USB1 host enabled={state[0]} mounted={state[1]} "
          f"rx_packet_bytes={u14(state[10], state[11])}")

    blob = bytearray()
    total = None
    while total is None or len(blob) < total:
        offset = len(blob)
        reply = nb.request(CMD_GET_USB_HOST_DESC, [offset & 0x7F, offset >> 7])
        total = u14(reply[0], reply[1])
        count = reply[4]
        if count == 0:
            break
        blob += bytes((reply[5 + 2 * i] << 4) | reply[6 + 2 * i] for i in range(count))

    if len(blob) < 28 or blob[0] != 1:
        sys.exit(f"no capture yet (got {len(blob)} bytes); plug the device into USB1 and retry")
    print(f"mount attempts={blob[1]} last stage={blob[2]} ({STAGES.get(blob[2], '?')}) "
          f"stage ret=0x{blob[3]:02x} parser ret=0x{blob[4]:02x}")
    dev = blob[6:6 + blob[5]]
    if len(dev) >= 18:
        print(f"device: {dev[9]:02x}{dev[8]:02x}:{dev[11]:02x}{dev[10]:02x} "
              f"bcdUSB={dev[3]:x}.{dev[2]:02x} maxPacket0={dev[7]} configs={dev[17]}")
        print("  " + dev.hex(" "))
    total_len = blob[24] | blob[25] << 8
    cfg = bytes(blob[28:28 + (blob[26] | blob[27] << 8)])
    print(f"config wTotalLength={total_len}, captured {len(cfg)} bytes")
    if cfg:
        print("  " + cfg.hex(" "))
        print("\n".join(decode(cfg)))


if __name__ == "__main__":
    main()
