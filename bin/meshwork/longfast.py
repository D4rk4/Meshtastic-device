"""Two disposable meshtasticd SimRadio nodes. No BLE, production radio or external gateway."""

import argparse
import sqlite3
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
        self.codec = subprocess.Popen(
            [args.codec], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True
        )
        stack.callback(shutdown, self.codec)

    def call(self, op, b=b"\0"):
        print(op, b.hex(), file=self.codec.stdin, flush=True)
        name, _, data = self.codec.stdout.readline().strip().partition(" ")
        if name not in ("cleared", "wire", "miss", "repair", "data"):
            raise ValueError(name)
        return name, bytes.fromhex(data)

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


def message(op, req, obj, payload, status=0):
    assert len(payload) <= 160
    return struct.pack("<2sBBQIBB", b"MW", 2, op, req, obj, 0, status) + payload


def run(link, path):
    a, b = link.nodes
    link.trace = False
    results = []
    request_body = (
        "Проверь gateway/queue.go и тесты. "
        + "retry_after_disconnect=42; " * 3
        + "Send a report."
    ).encode()
    report = (
        "Task #42\n" + "gateway/queue.go passed. " * 4 + "Все проверки пройдены."
    ).encode()

    def gateway(data):
        # The single side effect is a durable insert in a disposable database.
        with contextlib.closing(sqlite3.connect(path / "ledger.db")) as db, db:
            db.execute(
                "CREATE TABLE IF NOT EXISTS tasks(peer INTEGER, id BLOB, payload BLOB, result BLOB, PRIMARY KEY(peer,id))"
            )
            req = data[4:12]
            found = db.execute(
                "SELECT payload,result FROM tasks WHERE peer=? AND id=?", (a.id, req)
            ).fetchone()
            if found:
                if found[0] != data:
                    raise ValueError("ID conflict")
                return found[1], True
            assert data[3] == 4 and data[12:16] == (21).to_bytes(4, "little")
            result = message(132, int.from_bytes(req, "little"), 42, report, 4)
            db.execute("INSERT INTO tasks VALUES (?,?,?,?)", (a.id, req, data, result))
            return result, False

    def trial(label, req, raw=False, loss=False, evict=None, body=request_body):
        t = now()
        offset = len(link.events)
        sent = []

        def deliver(src, dst, original):
            name, packet = src.call("literal" if raw else "encode", original)
            if evict == dst.name:
                dst.call("clear")
            for _ in range(3):
                sent.append(
                    (
                        src.name,
                        ["raw", "lz", "dre", "miss"][packet[18] & 3],
                        len(packet),
                    )
                )
                received = link.transfer(src, dst, packet)
                event, packet = dst.call("receive", received)
                if event == "data":
                    assert packet == original
                    return packet
                assert event in ("miss", "repair")
                src, dst = dst, src
            raise AssertionError("repair budget")

        link.drop = loss
        request = message(4, req, 21, body)
        response, duplicate = gateway(deliver(a, b, request))
        got = deliver(b, a, response)
        assert got[18:] == report and got[4:12] == request[4:12]
        events = [
            e
            for e in link.events[offset:]
            if e["packet"] in link.ids or e["request"] in link.ids
        ]
        row = dict(
            label=label,
            request=req,
            duplicate=duplicate,
            frames=sent,
            body_bytes=len(request) + len(response) - 36,
            wire_bytes=sum(n for _, _, n in sent),
            tx=len(events),
            air_bytes=sum(e["bytes"] for e in events),
            air_ms=sum(e["air_ms"] for e in events),
            elapsed_ms=round((now() - t) * 1000),
            digest=hashlib.sha256(request[18:] + got[18:]).hexdigest(),
        )
        assert len(events) == 2 * len(sent) + int(loss), events
        assert sum(e["drop"] for e in events) == int(loss)
        results.append(row)
        print(json.dumps(row), flush=True)
        return [s[1] for s in sent]

    assert trial("raw", 101, raw=True) == ["raw", "raw"]
    a.call("clear")
    b.call("clear")
    assert trial("cold", 102) == ["lz", "lz"]
    assert trial("warm", 103) == ["dre", "dre"]
    assert trial("partial", 104, body=request_body[:-10] + b"new result") == [
        "dre",
        "dre",
    ]
    assert trial("receiver_reset", 105, evict="B")[:3] == ["dre", "miss", "raw"]
    assert trial("client_reset", 106, evict="A")[-3:] == ["dre", "miss", "raw"]
    trial("first_packet_lost", 107, loss=True)
    trial("repeat_command", 107)
    assert results[-1]["duplicate"]
    # Same logical ID, different canonical content. Exercise both directions on the wire.
    conflict = message(4, 107, 21, b"different command")
    _, wire = a.call("encode", conflict)
    event, decoded = b.call("inspect", link.transfer(a, b, wire))
    assert event == "data" and decoded == conflict
    try:
        gateway(decoded)
    except ValueError:
        reject = message(255, 107, 0, b"ID conflict", 8)
        _, wire = b.call("encode", reject)
        assert a.call("receive", link.transfer(b, a, wire)) == ("data", reject)
    else:
        raise AssertionError("conflict accepted")
    with contextlib.closing(sqlite3.connect(path / "ledger.db")) as db:
        tasks = db.execute("SELECT COUNT(*) FROM tasks").fetchone()[0]
        assert tasks == 7
    return results


def main():
    if not __debug__:
        raise RuntimeError("Run without -O so all checks are enabled")
    parser = argparse.ArgumentParser()
    parser.add_argument("--firmware", required=True)
    parser.add_argument("--codec", required=True)
    parser.add_argument("--output", default="longfast.json")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as work, contextlib.ExitStack() as stack:
        path = pathlib.Path(work)
        nodes = [Node(path, i, args, stack) for i in range(2)]
        link = Link(nodes)
        link.boot()
        results = run(link, path)
        link.pause(1)
        evidence = {}
        for node in nodes:
            log = node.log.read_text(errors="replace")
            info = [
                s.split("] ")[-1]
                for s in log.splitlines()
                if any(
                    t in s
                    for t in (
                        "Set radio: region=",
                        "numFreqSlots:",
                        "Slot time:",
                        "sim init success",
                    )
                )
            ]
            assert (
                "region=EU_868, name=LongFast" in log
                and "250.000kHz" in log
                and "sim init success" in log
            )
            assert "Packet decrypted using PKI" in log
            evidence[node.name] = dict(
                id=node.id,
                settings=info,
                pkc_decryptions=log.count("Packet decrypted using PKI"),
                tx_ms=[int(t) for t in re.findall(r"Packet TX: (\d+)ms", log)],
            )
            # SimRadio can also send background frames. Check every measured duration in order.
            times = iter(evidence[node.name]["tx_ms"])
            for event in link.events:
                if event["sender"] == node.name and (
                    event["packet"] in link.ids or event["request"] in link.ids
                ):
                    assert event["air_ms"] in times, event
            evidence[node.name]["airtime_matched"] = True
        report = dict(
            nodes=evidence,
            preset="LONG_FAST",
            region="EU_868",
            tests=results,
            events=link.events,
            stored_tasks=7,
            conflict_rejected=True,
        )
        pathlib.Path(args.output).write_text(json.dumps(report, indent=2) + "\n")
        print(
            "PASS two SimRadio daemons, authenticated transfer, cache repair, loss and duplicate suppression"
        )


if __name__ == "__main__":
    main()
