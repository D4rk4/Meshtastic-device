"""Two disposable meshtasticd SimRadio nodes. No BLE, production radio or external gateway."""

import argparse
import re
import contextlib
import hashlib
import json
import math
import pathlib
import select
import socket
import struct
import subprocess
import tempfile
import time

from meshtastic.protobuf import (
    mesh_pb2 as mesh,
    portnums_pb2 as ports,
    config_pb2,
    localonly_pb2,
)

now = time.monotonic
SYNC = b"\x94\xc3"


def air(n):
    # RadioInterface::computeTimeOnAirMsec, LongFast and 16-byte mesh header.
    return int(
        8.192 * (16 + 4.25 + 8 + 5 * math.ceil((8 * (16 + n) - 44 + 28 + 16) / 44))
    )


class Node:
    def __init__(self, path, index, args, stack):
        self.name = "AB"[index]
        self.ready = False
        self.id = 0
        self.lora = None
        self.buf = b""
        self.users = {}
        self.log = path / (self.name + ".log")
        cfg = path / (self.name + ".yaml")
        cfg.write_text(
            "Lora:\n  Module: sim\nGeneral:\n  MaxNodes: 48\n  MaxMessageQueue: 100\nConfig:\n  EnableUDP: false\n"
        )
        with socket.socket() as test:
            test.bind(("127.0.0.1", 0))
            port = test.getsockname()[1]
        log = stack.enter_context(self.log.open("wb"))
        command = [
            args.firmware,
            "-h",
            str(index + 1001),
            "-p",
            str(port),
            "-d",
            str(path / self.name),
            "-c",
            str(cfg),
        ]
        # First boot creates a fresh virtual filesystem, never read a host config.
        prefs = path / self.name / "prefs" / "config.proto"
        initial = subprocess.Popen(
            command, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL
        )
        try:
            for _ in range(100):
                if prefs.exists() and prefs.stat().st_size > 0:
                    break
                time.sleep(0.05)
            time.sleep(0.5)
        finally:
            shutdown(initial)
        config = localonly_pb2.LocalConfig.FromString(prefs.read_bytes())
        config.lora.region = config_pb2.Config.LoRaConfig.EU_868
        config.lora.use_preset = True
        config.lora.modem_preset = config_pb2.Config.LoRaConfig.LONG_FAST
        prefs.write_bytes(config.SerializeToString())
        self.daemon = subprocess.Popen(command, stdout=log, stderr=log)
        stack.callback(shutdown, self.daemon)
        for _ in range(250):
            if self.daemon.poll() is not None:
                raise RuntimeError("native startup failed")
            try:
                self.sock = stack.enter_context(
                    socket.create_connection(("127.0.0.1", port), 0.5)
                )
                break
            except OSError:
                time.sleep(0.1)
        else:
            raise TimeoutError("native API")
        self.sock.settimeout(4)
        self.write(mesh.ToRadio(want_config_id=551))

    def write(self, msg):
        b = msg.SerializeToString()
        self.sock.sendall(SYNC + len(b).to_bytes(2, "big") + b)

    def read(self):
        b = self.sock.recv(16384)
        if not b:
            raise EOFError(self.name)
        self.buf += b
        while len(self.buf) >= 4:
            if not self.buf.startswith(SYNC):
                self.buf = self.buf[1:]
                continue
            end = 4 + int.from_bytes(self.buf[2:4], "big")
            if len(self.buf) < end:
                return
            f = mesh.FromRadio.FromString(self.buf[4:end])
            self.buf = self.buf[end:]
            if f.HasField("my_info"):
                self.id = f.my_info.my_node_num
            elif f.HasField("node_info"):
                self.users[f.node_info.num] = f.node_info.user
            elif f.HasField("config") and f.config.HasField("lora"):
                self.lora = f.config.lora
            elif f.config_complete_id == 551:
                self.ready = True
            elif f.HasField("queueStatus") and f.queueStatus.res:
                print("queue error", self.name, f.queueStatus.res, flush=True)
            elif f.HasField("packet"):
                yield f.packet


def shutdown(p):
    if p.poll() is None:
        p.terminate()
        try:
            p.wait(2)
        except subprocess.TimeoutExpired:
            p.kill()
            p.wait()


class Link:
    def __init__(self, nodes):
        self.nodes = nodes
        self.events = []
        self.pending = []
        self.rx = []
        self.acked = set()
        self.announced = set()
        self.ids = {}
        self.drop = False
        self.trace = True
        self.start = now()

    def send(self, node, other, data, ident=None):
        ident = ident or (0x35300000 + len(self.ids) + 1)
        assert ident not in self.ids
        p = mesh.MeshPacket(
            to=other.id, id=ident, want_ack=True, pki_encrypted=True, hop_limit=3
        )
        p.decoded.portnum = ports.PRIVATE_APP
        p.decoded.payload = data
        self.ids[ident] = (node.name, len(data))
        node.write(mesh.ToRadio(packet=p))
        return ident

    def step(self, delay):
        for due, node, p in list(self.pending):
            if due <= now():
                self.pending.remove((due, node, p))
                node.write(mesh.ToRadio(packet=p))
        wait = min([delay, 0.1] + [max(0, t - now()) for t, _, _ in self.pending])
        ready = select.select([i.sock for i in self.nodes], [], [], wait)[0]
        for i, node in enumerate(self.nodes):
            if node.sock not in ready:
                continue
            other = self.nodes[1 - i]
            for p in node.read():
                src = getattr(p, "from")
                port = p.decoded.portnum
                if port == ports.SIMULATOR_APP:
                    wrapper = mesh.Compressed.FromString(p.decoded.payload)
                    if src != node.id or p.to not in (other.id, 0xFFFFFFFF):
                        continue
                    size = len(wrapper.data)
                    if wrapper.portnum:
                        d = mesh.Data()
                        d.CopyFrom(p.decoded)
                        d.portnum = wrapper.portnum
                        d.payload = wrapper.data
                        size = len(d.SerializeToString())
                    if self.trace:
                        print(
                            "TX",
                            node.name,
                            src,
                            p.to,
                            p.id,
                            wrapper.portnum,
                            size,
                            p.pki_encrypted,
                            flush=True,
                        )
                    tracked = p.id in self.ids
                    if tracked:
                        assert wrapper.portnum == 0 and p.pki_encrypted and size > 0
                    loss = tracked and self.drop
                    if loss:
                        self.drop = False
                    self.events.append(
                        dict(
                            sender=node.name,
                            packet=p.id,
                            request=p.decoded.request_id,
                            port=wrapper.portnum,
                            pki=p.pki_encrypted,
                            bytes=size + 16,
                            air_ms=air(size),
                            drop=loss,
                            relative_ms=round((now() - self.start) * 1000),
                        )
                    )
                    if loss:
                        continue
                    p.rx_snr = 8.5
                    p.rx_rssi = -84
                    self.pending.append((now() + air(size) / 1000, other, p))
                elif port == ports.NODEINFO_APP and src == other.id:
                    self.announced.add(src)
                elif port == ports.ROUTING_APP:
                    reason = mesh.Routing.FromString(p.decoded.payload).error_reason
                    if self.trace:
                        print(
                            "ROUTE",
                            node.name,
                            src,
                            p.decoded.request_id,
                            reason,
                            flush=True,
                        )
                    if not reason and src == other.id:
                        self.acked.add(p.decoded.request_id)
                elif port == ports.PRIVATE_APP and src == other.id and p.to == node.id:
                    assert p.pki_encrypted
                    self.rx.append((node.name, p.id, bytes(p.decoded.payload)))

    def until(self, condition, timeout):
        end = now() + timeout
        while not condition():
            if now() >= end:
                raise TimeoutError(str((self.announced, len(self.events), self.acked)))
            self.step(end - now())

    def pause(self, t):
        end = now() + t
        while now() < end:
            self.step(end - now())

    def transfer(self, a, b, data, ident=None):
        ident = self.send(a, b, data, ident)
        self.until(
            lambda: any(n == b.name and k == ident for n, k, _ in self.rx)
            and ident in self.acked,
            48,
        )
        matches = [x for n, k, x in self.rx if n == b.name and k == ident]
        assert matches == [data], (len(matches), ident)
        return matches[0]

    def boot(self):
        self.until(lambda: all(n.ready for n in self.nodes), 30)
        for n in self.nodes:
            assert (
                n.lora
                and n.lora.region == config_pb2.Config.LoRaConfig.EU_868
                and n.lora.use_preset
                and n.lora.modem_preset == config_pb2.Config.LoRaConfig.LONG_FAST
            )
            print(
                "NODE",
                n.name,
                n.id,
                "LONG_FAST",
                n.lora.region,
                n.lora.tx_enabled,
                "pub",
                len(n.users[n.id].public_key) if n.id in n.users else "-",
                flush=True,
            )
        assert self.nodes[0].id != self.nodes[1].id
        self.until(lambda: len(self.announced) == 2, 80)
        self.pause(2)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--firmware", required=True)
    parser.add_argument("--output", default="longfast.json")
    args = parser.parse_args()
    assert __debug__
    with tempfile.TemporaryDirectory() as work, contextlib.ExitStack() as stack:
        a, b = [Node(pathlib.Path(work), i, args, stack) for i in range(2)]
        link = Link([a, b])
        link.boot()
        link.trace = False
        rows = []
        for op in range(1, 15):
            prefix = struct.pack("<2sBBQ", b"MW", 3, op, 1000 + op)
            object_request = op in (4, 5, 7, 12, 13)
            task = 21 if op == 4 else 42
            if op == 14:
                fields = b""
            elif op in (1, 11):
                fields = bytes(1)
            elif op == 2:
                fields = bytes(5)
            elif object_request:
                prompt = b"test" if op in (4, 5) else b""
                fields = struct.pack("<IBB", task, 0, len(prompt)) + prompt
            else:
                fields = struct.pack("<I", 83 if op in (9, 10) else task)
            start = len(link.events)
            q = link.transfer(a, b, prefix + fields)
            if object_request:
                body = b"Done"
                stream = (
                    struct.pack("<IBH", 42, 9, len(body))
                    + hashlib.sha256(body).digest()[:16]
                    + body
                )
                response = q[:3] + bytes([128]) + q[4:12] + bytes([0, 1]) + stream
            else:
                if op == 14:
                    body = bytes([0, 0, 1, 1])
                elif op in (1, 2, 11):
                    body = bytes(2)
                elif op == 8:
                    body = struct.pack("<IB", 83, 5) + b"Check test action"
                else:
                    body = struct.pack("<IB", 42, 9) + b"Done"
                response = q[:3] + bytes([0x90 | op]) + q[4:12] + body
            reply = link.transfer(b, a, response)
            assert reply == response and reply[4:12] == q[4:12]
            events = [
                e
                for e in link.events[start:]
                if e["packet"] in link.ids or e["request"] in link.ids
            ]
            rows.append(
                dict(
                    op=op,
                    wire=len(q) + len(reply),
                    tx=len(events),
                    air_ms=sum(e["air_ms"] for e in events),
                )
            )
        link.pause(1)
        for node in (a, b):
            log = node.log.read_text(errors="replace")
            assert (
                "region=EU_868, name=LongFast" in log
                and "Packet decrypted using PKI" in log
            )
            times = iter(int(t) for t in re.findall(r"Packet TX: (\d+)ms", log))
            for event in link.events:
                if event["sender"] == node.name and (
                    event["packet"] in link.ids or event["request"] in link.ids
                ):
                    assert event["air_ms"] in times
        pathlib.Path(args.output).write_text(
            json.dumps(
                dict(profile="LONG_FAST", protocol=3, verified=True, operations=rows),
                indent=2,
            )
        )
        print("PASS 14 MW3 operations, encrypted LongFast and ACKs")


if __name__ == "__main__":
    main()
