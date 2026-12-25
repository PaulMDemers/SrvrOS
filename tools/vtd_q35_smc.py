"""Synthetic SMC timer for disposable Q35. No host SMC access.

The guest's second serial port terminates at a private socketpair. An outside
timer counts from either duration staging or job commit. The shutdown
action becomes eligible at job commit, before its reply.
Progress, serial output and the DMA observer cannot renew the deadline.
"""
import signal
import socket
import threading
import time


REFUSAL = {"storage-smc-held": "inherited SMC state, no changes or DMA grant",
           "storage-smc-foreign": "inherited SMC state, no changes or DMA grant",
           "storage-smc-stage": "uncertain SMC duration, no job or DMA grant",
           "storage-smc-stale": "stale SMC duration, no job or DMA grant",
           "storage-smc-stuck": "SMC countdown unchanged, no refresh or DMA grant",
           "storage-smc-ack": "uncertain SMC job, no retry or DMA grant"}
ACTIVE = ("storage-smc-silent", "storage-smc-lost")
CASES = (*REFUSAL, *ACTIVE)
SECONDS = 6


class Controller:
    def __init__(self, case):
        self.case = case
        self.clock = None
        self.origin = self.fired = None
        self.readings = []

    def __enter__(self):
        self.port, self.guest = socket.socketpair()
        self.port.settimeout(50)
        return self

    def __exit__(self, *exc):
        if self.clock:
            self.clock.cancel()
            self.clock.join()
        self.port.close()
        self.guest.close()

    def attach(self, args):
        fd = self.guest.fileno()
        args.extend(["-chardev", f"socket,id=timer,fd={fd}", "-device", "isa-serial,chardev=timer,index=1,iobase=0x508"])
        return (fd,)

    def expect(self, request):
        for byte in request:
            actual = self.port.recv(1)
            if actual != bytes([byte]):
                raise RuntimeError(f"expected {byte:#x} in SMC request, got {actual!r}")

    def sample(self, job, duration):
        for key, descriptor in ((b"NATJ", b"\x01ui8 \xc0"), (b"NATi", b"\x02ui16\xc0")):
            self.expect(b"\x13"+key+b"\x06")
            self.port.sendall(descriptor)
        for i in range(2):
            self.expect(b"\x10NATJ\x01")
            self.port.sendall(bytes([job]))
            if not i:
                self.expect(b"\x10NATi\x02")
                if self.origin is not None:
                    duration = max(0, SECONDS-int(time.monotonic()-self.origin))
                self.readings.append((job, duration))
                self.port.sendall(duration.to_bytes(2, "big"))

    def serve(self, vm):
        self.guest.close()
        if self.case in ("storage-smc-held", "storage-smc-foreign"):
            self.sample(2 if self.case == "storage-smc-held" else 0, 17)
            return
        self.sample(0, 0)
        self.expect(b"D"+SECONDS.to_bytes(2, "big"))
        if self.case == "storage-smc-stage":
            return
        staged = time.monotonic()
        if self.case == "storage-smc-lost":
            self.origin = staged
        self.port.sendall(b"D")
        self.sample(0, SECONDS)
        if self.case == "storage-smc-stale":
            return
        self.expect(b"S\x01")

        def expire():
            if vm.poll() is None:
                self.fired = time.monotonic()
                vm.kill()

        if self.case != "storage-smc-stuck":
            committed = time.monotonic()
            if not 0 <= committed-staged < 0.5:
                raise RuntimeError("late simulated job selection")
            if self.origin is None:
                self.origin = committed
            self.clock = threading.Timer(SECONDS-(committed-self.origin), expire)
            self.clock.start()
        if self.case == "storage-smc-ack":
            return  # The job took effect. Suppress its reply.
        self.port.sendall(b"S")
        self.sample(1, SECONDS)
        self.sample(1, SECONDS)
        if self.case in ACTIVE:
            self.sample(1, SECONDS)
            self.sample(1, SECONDS)

    def verify(self, status):
        if self.port.recv(1):
            raise RuntimeError("unexpected SMC access after final sample")
        if self.clock:
            if (status != -signal.SIGKILL or self.fired is None or
                    not SECONDS <= self.fired-self.origin < SECONDS+1):
                raise RuntimeError("missing independent SMC expiry")
        elif status != 33 or self.case not in REFUSAL or self.case == "storage-smc-ack":
            raise RuntimeError("unexpected SMC timer refusal")
        elapsed = round(self.fired-self.origin, 3) if self.fired else None
        print("SMC model", self.case, "job/count", self.readings, "expiry seconds", elapsed)
