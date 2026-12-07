#!/usr/bin/env python3
"""Exercise the beta's real raw-terminal input and restoration through a PTY."""
import fcntl
import os
import pty
import re
import select
import signal
import struct
import subprocess
import sys
import termios
import tempfile
import time

CSI = re.compile(rb"\x1b\[[0-?]*[ -/]*[@-~]")


def run(binary):
    master, slave = pty.openpty()
    fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack("HHHH", 36, 160, 0, 0))
    original = termios.tcgetattr(slave)
    process = subprocess.Popen([binary], stdin=slave, stdout=slave, stderr=slave)
    captured = bytearray()

    def read(seconds=0.18):
        end = time.monotonic() + seconds
        chunk = bytearray()
        while time.monotonic() < end:
            if select.select([master], [], [], max(0, end-time.monotonic()))[0]:
                try:
                    data = os.read(master, 65536)
                except OSError:
                    break
                chunk.extend(data)
        captured.extend(chunk)
        return CSI.sub(b"", chunk).decode("utf-8", errors="replace")

    def send(data):
        os.write(master, data)
        return read()

    try:
        initial = read(0.35)
        assert "Now Playing" in initial and "Events" not in initial and "SIMULATED" in initial
        assert b"48;2;0;0;255m" in captured, "CALL status background missing"
        assert "EDIT Frequency" in send(b"f")
        result = send(b"99x.5\t")
        assert "99.5" in result and "99x" not in result
        assert "setting applied" not in result, "Value applied before Enter"
        assert "99.5" in send(b"\r")
        event_page = send(b"\x1b[C\x1b[C")
        assert "2 Events" in event_page and "Frequency = 99.5" in event_page
        assert "2 Now Playing" in send(b"\x1b[D\x1b[D")
        send(b"1")

        send(b"s")
        result = send(b"-999\r")
        assert "Use -120 to 0" in result
        send(b"\x1b")  # A lone Escape must cancel after its sequence timeout.
        assert process.poll() is None

        send(b"2i")
        result = send(b"q")
        assert process.poll() is None, "q incorrectly quit while editing text"
        assert "Filter: q" in result
        send(b"\x1b")

        send(b"m")
        # Deliberately split an escape sequence across reads.
        os.write(master, b"\x1b[")
        time.sleep(0.01)
        result = send(b"C")
        assert "On" in result
        assert "Mute: On" in send(b"\r")
        assert "2 Events" in send(b"\x1b[C\x1b[C")
        assert "2 Now Playing" in send(b"\x1b[D\x1b[D")

        fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack("HHHH", 18, 60, 0, 0))
        assert "Please resize" in read()
        fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack("HHHH", 24, 80, 0, 0))
        assert "Now Playing" in read()
        settings = send(b"\x1b[20~")
        assert "Settings" in settings and "Now Playing" not in settings
        assert b"48;2;37;37;41m" in captured, "Grey settings background missing"
        assert b"38;2;230;93;101" in captured, "Red settings accent missing"
        for header in ("Control calibration", "Aliases", "Calibration time"):
            assert header in settings
        for duplicate in ("Frequency:", "Volume:", "Squelch:", "Sample rate:", "Filter:", "Sort:", "Pause:", "Limit:", "Profile:"):
            assert duplicate not in settings
        assert "EDIT" not in send(b"v")
        assert "EDIT Calibration time" in send(b"c")
        result = send(b"12x\r")
        assert "Calibration time: 12" in result and "12x" not in result
        assert "Now Playing" in send(b"\x1b[20~")
        assert "Settings" in send(b"\x1b[<0;70;1M")  # Top-right button, 80 columns.
        assert "Now Playing" in send(b"\x1b")
        assert "2 Profile Setup" in send(b"\x1b[D")
        assert "2 Events" in send(b"\x1b[D")
        assert "2 Aliases" in send(b"\x1b[D")
        assert "2 Now Playing" in send(b"\x1b[D")
        send(b"q")
        process.wait(timeout=3)
        assert process.returncode == 0
        assert termios.tcgetattr(slave) == original, "Terminal attributes not restored"
        assert b"\x1b[?1049l" in captured, "Alternate screen not restored"
        print("BSDR PTY integration passed (editing, validation, choices, resize, cleanup)")
    finally:
        if process.poll() is None:
            process.send_signal(signal.SIGTERM)
            process.wait(timeout=3)
        os.close(master)
        os.close(slave)


def check_fps(binary):
    for invalid in ("0", "61", "30x"):
        result = subprocess.run([binary, "--fps", invalid], capture_output=True)
        assert result.returncode == 2
    master, slave = pty.openpty()
    fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack("HHHH", 20, 90, 0, 0))
    process = subprocess.Popen([binary, "--fps", "60"], stdin=slave, stdout=slave, stderr=slave)
    captured = bytearray()
    seconds = 2.0
    end = time.monotonic() + seconds
    try:
        while time.monotonic() < end:
            if select.select([master], [], [], max(0, end-time.monotonic()))[0]:
                captured.extend(os.read(master, 65536))
        frames = captured.count(b"\x1b[5;1H")
        assert frames >= 50, f"Too few spectrum updates at 60 FPS: {frames} in {seconds}s"
        assert b"60 FPS" in captured
        print(f"BSDR spectrum output: {frames / seconds:.1f} updates/s at 60 FPS target (PTY, 90x20)")
    finally:
        process.send_signal(signal.SIGTERM)
        process.wait(timeout=3)
        os.close(master)
        os.close(slave)


def check_live(binary):
    # Controlled fixture exercises the real byte-stream path without claiming RF.
    with tempfile.TemporaryDirectory(prefix="bsdr-iq-test-") as directory:
        source = os.path.join(directory, "iq-source")
        pidfile = os.path.join(directory, "pids")
        with open(source, "w") as output:
            output.write("#!/usr/bin/env python3\n"
                         "import math, os, time\n"
                         f"with open({pidfile!r}, 'a') as f: f.write(str(os.getpid())+'\\n')\n"
                         "chunk=bytes(round(127.5+100*v) for i in range(2048) "
                         "for v in (math.cos(2*math.pi*i/16), math.sin(2*math.pi*i/16)))\n"
                         "while True:\n os.write(1,chunk); time.sleep(.002)\n")
        os.chmod(source, 0o700)
        master, slave = pty.openpty()
        fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack("HHHH", 20, 90, 0, 0))
        environment = dict(os.environ, BSDR_RTL_SDR=source,
                           BSDR_RTL_LOG=os.path.join(directory, "source.log"))
        process = subprocess.Popen([binary, "--rtl"], stdin=slave, stdout=slave,
                                   stderr=slave, env=environment)

        def receive(seconds=0.3):
            captured = bytearray()
            end = time.monotonic()+seconds
            while time.monotonic() < end:
                if select.select([master], [], [], max(0, end-time.monotonic()))[0]:
                    captured.extend(os.read(master, 65536))
            return CSI.sub(b"", captured).decode("utf-8", errors="replace")

        try:
            initial = receive(0.6)
            assert "REAL INPUT" in initial and "Live RTL-SDR IQ" in initial
            assert "decoder not connected" in initial
            assert "County Services" not in initial and "North Dispatch" not in initial
            # Applying frequency restarts acquisition; event log records the request.
            os.write(master, b"1f100\r")
            receive(0.4)
            with open(pidfile) as source_pids:
                pids = [int(line) for line in source_pids]
            assert len(pids) == 2, "Retuning did not restart source"
            os.write(master, b"\x1b[C\x1b[C")
            assert "Frequency = 100" in receive()
            os.kill(pids[-1], signal.SIGTERM)
            disconnected = receive()
            assert "check USB" in disconnected or "RTL-SDR stopped" in disconnected
            os.write(master, b"q")
            receive()
            process.wait(timeout=3)
            for pid in pids:
                try:
                    os.kill(pid, 0)
                except ProcessLookupError:
                    pass
                else:
                    raise AssertionError(f"Capture process {pid} leaked")
            print("BSDR live-input fixture passed (IQ, no demo calls, retune, disconnect, cleanup)")
        finally:
            if process.poll() is None:
                process.send_signal(signal.SIGTERM)
                process.wait(timeout=3)
            os.close(master)
            os.close(slave)


if __name__ == "__main__":
    binary = os.path.abspath(sys.argv[1])
    run(binary)
    check_fps(binary)
    check_live(binary)
