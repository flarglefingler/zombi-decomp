#!/usr/bin/env python3
"""The co-op transport (engine/src/Host/Network, docs/after-finishing/coop.md 5.4 and 5.7), through zd_net_test.

It needs no game data and no engine build: zd_net_test is found beside the engine's build (ZD_NET_TEST, then the folder
of ZD_DUMP, then engine/build) and, when it is not there, built on its own into out/net-build (Host/Tools/Net/Net.cmake;
the first configure downloads the pinned ENet). Every process is started and stopped by this script, by its PID.

 - zd_net_test --self-check, twice: the framing and its refusals, the loopback transport, the simulated link, discovery,
   the handshake (accept, wrong version, wrong data, wrong build, full session, leave, lost, host quit, rejoin), a fuzz
   of the session with garbage and the same session over real UDP; the two runs print the same simulated-link
   delivery and drop hashes (the repeatability proof);
 - two processes over loopback UDP on a free port the script picks: the handshake, 200 unreliable states and ten
   reliable events each way, none lost, the events in order, the round trip and the packet counts;
 - the same host refusing a guest with another protocol version and one with other game data (with their reason codes),
   and then taking a good guest;
 - the simulated link in two real processes (latency 60 ms, jitter 20 ms, 10 % loss, 5 % duplication, a seed for each
   side), run twice: the same packets dropped and duplicated both times (the drop hashes), every lost state accounted
   for by the sender's own count, the reliable events complete and in order, the round trip as long as the latency.
The lines it prints are the same on every run (no port, no timing), so the regress baseline can hold them."""
import os
import re
import shutil
import socket
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TIMEOUT_SECONDS = 90
SIMULATION = "latency_ms=60,jitter_ms=20,loss=0.1,dup=0.05"
FRAMES = 200
EVENTS = 10
processes = []


def find_tool():
    """zd_net_test: the environment's, beside the engine's other tools, or built on its own."""
    candidates = []
    if os.environ.get("ZD_NET_TEST"):
        candidates.append(Path(os.environ["ZD_NET_TEST"]))
    if os.environ.get("ZD_DUMP"):
        candidates.append(Path(os.environ["ZD_DUMP"]).parent / "zd_net_test")
    candidates.append(ROOT / "engine/build/zd_net_test")
    for candidate in candidates:
        if candidate.is_file():
            return candidate
    build = ROOT / "out/net-build"
    cmake, ninja = shutil.which("cmake"), shutil.which("ninja")
    assert cmake and ninja, "zd_net_test is not built and cmake or ninja is missing (brew install cmake ninja)"
    if not (build / "build.ninja").is_file():
        subprocess.run([cmake, "-S", str(ROOT / "engine/src/Host/Tools/Net"), "-B", str(build), "-G", "Ninja"], check=True,
                       stdout=subprocess.DEVNULL)
    subprocess.run([ninja, "-C", str(build), "-j", "2"], check=True, stdout=subprocess.DEVNULL)
    return build / "zd_net_test"


def free_port():
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
        probe.bind(("127.0.0.1", 0))
        return probe.getsockname()[1]


def fields(line):
    """`NET-STATES role=host sent=200 text="a b"` as ('NET-STATES', {'role': 'host', ...})."""
    tag, _, rest = line.partition(" ")
    return tag, {key: value.strip('"') for key, value in re.findall(r'(\w+)=("[^"]*"|\S+)', rest)}


def lines_of(output):
    return [fields(line) for line in output.splitlines() if line.startswith("NET-")]


def one(lines, tag, role=None):
    found = [values for name, values in lines if name == tag and (role is None or values.get("role") == role)]
    assert len(found) == 1, f"{tag} {role or ''}: {len(found)} lines in {lines}"
    return found[0]


def start(tool, *args):
    process = subprocess.Popen([str(tool), *args], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    processes.append(process)
    return process


def finish(process):
    """Waits for a process to end and returns its output and status."""
    try:
        output, _ = process.communicate(timeout=TIMEOUT_SECONDS)
    except subprocess.TimeoutExpired:
        process.kill()
        output, _ = process.communicate()
        raise AssertionError(f"pid {process.pid} did not finish in {TIMEOUT_SECONDS} s: {output[-400:]}")
    return output, process.returncode


def start_host(tool, *args):
    """A host on a free port. The port is picked by this script; if it was taken in between, another is tried."""
    for _ in range(5):
        port = free_port()
        host = start(tool, "--host", str(port), *args)
        first = host.stdout.readline()
        if first.startswith("NET-LISTENING"):
            return host, port, first
        finish(host)
    raise AssertionError("no free UDP port for the host in five tries")


def self_check(tool):
    result = subprocess.run([str(tool), "--self-check"], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                            timeout=TIMEOUT_SECONDS)
    lines = lines_of(result.stdout)
    summary = one(lines, "NET-SELF-CHECK")
    failed = [values["name"] for name, values in lines if name == "NET-CHECK" and values["result"] != "ok"]
    assert result.returncode == 0 and summary["failed"] == "0" and not failed, f"self-check failed: {failed}\n{result.stdout[-800:]}"
    proof = [values for name, values in lines if name == "NET-CHECK" and values["name"] == "sim_same_seed_same_run"]
    assert len(proof) == 1 and "delivery_hash" in result.stdout, "the simulated link's repeatability line is missing"
    hashes = re.search(r"delivery_hash=(\w+) drop_hash=(\w+)", result.stdout).groups()
    return int(summary["passed"]), hashes


def plain_run(tool):
    host, port, _ = start_host(tool)
    guest = start(tool, "--join", f"127.0.0.1:{port}")
    guest_output, guest_status = finish(guest)
    host_output, host_status = finish(host)
    assert guest_status == 0 and host_status == 0, f"guest {guest_status}, host {host_status}\n{guest_output}\n{host_output}"
    results = {}
    for role, output in (("guest", guest_output), ("host", host_output)):
        lines = lines_of(output)
        handshake = one(lines, "NET-HANDSHAKE", role)
        assert handshake["result"] == "accepted" and handshake["player_id"] == "1", handshake
        states, events = one(lines, "NET-STATES", role), one(lines, "NET-EVENTS", role)
        assert states["received"] == str(FRAMES) and states["loss"] == "0" and states["duplicates"] == "0", states
        assert events["received"] == str(EVENTS) and events["in_order"] == "1", events
        assert one(lines, "NET-RESULT", role)["pass"] == "1"
        trip = one(lines, "NET-ROUNDTRIP", role)
        statistics = one(lines, "NET-STATS", role)
        assert float(trip["frames_mean"]) < 20 and int(statistics["packets_received"]) >= FRAMES + EVENTS, (trip, statistics)
        results[role] = lines
    assert "NET-PLAYER-LEFT" in host_output, "the host did not see the guest leave"
    print(f"ok   two processes over loopback UDP: the guest is player 1, {FRAMES} states and {EVENTS} reliable events each "
          "way, none lost, the events in order, the guest's leave seen by the host")


def refusals(tool):
    host, port, _ = start_host(tool)
    wrong_version = start(tool, "--join", f"127.0.0.1:{port}", "--protocol-version", "99")
    wrong_data = start(tool, "--join", f"127.0.0.1:{port}", "--fingerprint-byte", "9")
    seen = {}
    for name, process, reason in (("version", wrong_version, "ProtocolVersion"), ("data", wrong_data, "DataFingerprint")):
        output, status = finish(process)
        handshake = one(lines_of(output), "NET-HANDSHAKE")
        assert status == 3 and handshake["result"] == "refused" and handshake["reason"] == reason, (name, status, output)
        assert len(handshake["text"]) > 10, handshake
        seen[name] = handshake
    good = start(tool, "--join", f"127.0.0.1:{port}")
    good_output, good_status = finish(good)
    host_output, host_status = finish(host)
    assert good_status == 0 and host_status == 0, f"good guest {good_status}, host {host_status}\n{good_output}\n{host_output}"
    assert one(lines_of(good_output), "NET-HANDSHAKE")["player_id"] == "1", "the refused guests took a player number"
    assert one(lines_of(host_output), "NET-HANDSHAKE", "host")["player_id"] == "1", host_output
    print("ok   a host refuses another protocol version (ProtocolVersion) and other game data (DataFingerprint) with "
          "their reasons, and then takes a good guest as player 1")


def simulated_run(tool):
    host, port, _ = start_host(tool, "--sim", f"{SIMULATION},seed=11")
    guest = start(tool, "--join", f"127.0.0.1:{port}", "--sim", f"{SIMULATION},seed=22")
    guest_output, guest_status = finish(guest)
    host_output, host_status = finish(host)
    assert guest_status == 0 and host_status == 0, f"guest {guest_status}, host {host_status}\n{guest_output}\n{host_output}"
    summary = {}
    for role, output in (("guest", guest_output), ("host", host_output)):
        lines = lines_of(output)
        states, events = one(lines, "NET-STATES", role), one(lines, "NET-EVENTS", role)
        simulated = one(lines, "NET-SIM", role)
        assert states["loss_unexplained"] == "0", f"{role}: a state was lost that the sender did not drop: {states}"
        assert events["in_order"] == "1" and events["received"] == events["peer_sent"] == str(EVENTS), events
        assert int(simulated["dropped"]) > 0 and int(simulated["duplicated"]) > 0, simulated
        trip = one(lines, "NET-ROUNDTRIP", role)
        assert float(trip["frames_mean"]) >= 10, f"{role}: the round trip is shorter than the 60 ms each way: {trip}"
        summary[role] = (simulated["dropped"], simulated["duplicated"], simulated["drop_hash"], states["received"],
                         states["reordered"])
    return summary


def main():
    tool = find_tool()
    try:
        passed, first = self_check(tool)
        _, second = self_check(tool)
        assert first == second, f"the simulated link's hashes changed between two runs: {first} {second}"
        print(f"ok   zd_net_test --self-check: {passed} checks passed (framing, loopback, simulated link, discovery, "
              "handshake, fuzz, ENet over real UDP)")
        print(f"ok   the simulated link is repeatable across processes: delivery hash {first[0]}, drop hash {first[1]}")

        plain_run(tool)
        refusals(tool)

        one_run, another_run = simulated_run(tool), simulated_run(tool)
        assert one_run == another_run, f"the simulated link dropped other packets in a second run: {one_run} {another_run}"
        for role in ("host", "guest"):
            dropped, duplicated, drop_hash, received, reordered = one_run[role]
            print(f"ok   simulated link, two runs alike, the {role}'s side: its link dropped {dropped} and duplicated "
                  f"{duplicated} of what it sent (drop hash {drop_hash}); it received {received} states, {reordered} out "
                  "of order")
        print("ok   every state lost in the simulated runs is a state the sender dropped, the reliable events were "
              "complete and in order, the round trip was at least the latency each way")
    finally:
        # by PID, never by name: only what this script started
        for process in processes:
            if process.poll() is None:
                process.terminate()
        for process in processes:
            try:
                process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()


if __name__ == "__main__":
    main()
