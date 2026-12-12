"""Check the headless OSC/OSCQuery path without a camera or a Python worker."""
import http.client
import json
import os
from pathlib import Path
import socket
import struct
import subprocess
import sys
import tempfile
import time

host = "127.0.0.1"
with tempfile.TemporaryDirectory() as folder, socket.socket(type=socket.SOCK_DGRAM) as receiver:
    receiver.bind((host, 0))
    receiver.settimeout(5)
    recording = Path(folder) / "results.jsonl"
    recording.write_text('{"face":[]}\n' * 300, encoding="utf-8")
    service = subprocess.Popen(
        [sys.argv[1], "--replay", str(recording), "--osc-port", "0", "--http-port", "0",
         "--target", f"{host}:{receiver.getsockname()[1]}"],
        stderr=subprocess.PIPE, text=True,
        env={k: v for k, v in os.environ.items() if k not in ("DISPLAY", "WAYLAND_DISPLAY")},
    )
    try:
        log = next(line for line in service.stderr if line.startswith("MpOsc OSC "))
        osc, http_port = map(int, log.split()[2::2])

        def read(path):
            client = http.client.HTTPConnection(host, http_port, timeout=2)
            try:
                client.request("GET", path)
                return json.loads(client.getresponse().read())
            finally:
                client.close()

        assert b"/face/present" in receiver.recv(65535)
        assert read("/face/present")["VALUE"] == [False]
        for field, value in (("confidence", 0.8125), ("tracking", 0.125)):
            path = "/detection/" + field
            address = path.encode() + b"\0"
            packet = address + bytes(-len(address) % 4) + b",f\0\0" + struct.pack(">f", value)
            receiver.sendto(packet, (host, osc))
            deadline = time.monotonic() + 2
            while read(path)["VALUE"] != [value]:
                if time.monotonic() >= deadline:
                    raise RuntimeError(f"OSC write failed for {path}")
                time.sleep(0.02)
    finally:
        if service.poll() is None:
            service.terminate()
        service.wait(timeout=5)
