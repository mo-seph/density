"""Run firmware/tools/density_config.py's Board class against a fake serial port and print, as JSON,
the exact bytes it wrote for a put + reboot, a get and an info. web/test/serial.test.mjs runs
the same operations through web/js/serial.js and checks that the bytes are identical.

    python3 web/test/py_board_trace.py <file to put>
"""
import importlib.util
import json
import os
import sys
import types
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
TOOL = os.path.join(HERE, "..", "..", "firmware", "tools", "density_config.py")


class FakeSerial:
    """Answers like src/board/density_proto/console.cpp, with a log line thrown in."""

    def __init__(self, *a, **k):
        self.dtr = False
        self.written = bytearray()
        self.out = bytearray(b"[    100] some log line\r\n")
        self.files = {"/config.json": b'{"name":"on board"}\n'}
        self.pending = bytearray()
        self.put = None  # (path, len, crc)

    def reset_input_buffer(self):
        self.out = bytearray(b"[    101] another log line\r\n")

    def flush(self):
        pass

    def _reply(self, s):
        self.out += s.encode() + b"\r\n"

    def write(self, b):
        self.written += b
        self.pending += b
        while True:
            if self.put:
                path, n, crc = self.put
                if len(self.pending) < n:
                    return len(b)
                data, self.pending = bytes(self.pending[:n]), self.pending[n:]
                self.put = None
                if zlib.crc32(data) & 0xFFFFFFFF != crc:
                    self._reply("@ERR crc mismatch")
                else:
                    self.files[path] = data
                    self._reply("@OK %d" % n)
                continue
            i = self.pending.find(b"\n")
            if i < 0:
                return len(b)
            line, self.pending = self.pending[:i].decode(), self.pending[i + 1:]
            parts = line.split()
            if parts[0] == "@PUT":
                self.put = (parts[1], int(parts[2]), int(parts[3], 16))
                self._reply("@READY")
            elif parts[0] == "@GET":
                d = self.files[parts[1]]
                self._reply("@DATA %d %08x" % (len(d), zlib.crc32(d) & 0xFFFFFFFF))
                self.out += d + b"\r\n"
                self._reply("@OK")
            elif parts[0] == "@INFO":
                self._reply("@INFO density_proto Nov 26 2026 fs=1")
                self._reply("@FS mounted")
                self._reply("@OK")
            elif parts[0] == "@REBOOT":
                self._reply("@OK")

    def read(self, n=1):
        d, self.out = bytes(self.out[:n]), self.out[n:]
        return d


serial = types.ModuleType("serial")
serial.Serial = FakeSerial
serial.tools = types.ModuleType("serial.tools")
serial.tools.list_ports = types.ModuleType("serial.tools.list_ports")
sys.modules["serial"] = serial
sys.modules["serial.tools"] = serial.tools
sys.modules["serial.tools.list_ports"] = serial.tools.list_ports

spec = importlib.util.spec_from_file_location("density_config", TOOL)
dc = importlib.util.module_from_spec(spec)
spec.loader.exec_module(dc)
dc.time.sleep = lambda s: None

data = open(sys.argv[1], "rb").read()
b = dc.Board("fake")
trace = {}

b.s.written.clear()
b.put("/config.json", data)
b.send("@REBOOT")  # what main() does after a put
trace["put"] = b.s.written.hex()
trace["stored_ok"] = b.s.files["/config.json"] == data
b.s.out = bytearray()  # the board restarted: its unread "@OK" is gone

b.s.written.clear()
got = b.get("/config.json")
trace["get"] = b.s.written.hex()
trace["get_data"] = got.hex()

b.s.written.clear()
trace["info_lines"] = b.lines_until_ok("@INFO")
trace["info"] = b.s.written.hex()

print(json.dumps(trace))
