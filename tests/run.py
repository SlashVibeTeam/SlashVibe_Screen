#!/usr/bin/env python3
"""V6 Quick inspection client: Reuses the SMOKE reply queue subscribed to by the connection owner, without opening the serial port.

Library usage: await run(send_line, receive_line, selection=\"all\").
send_line(str) and receive_line() are both cancelable asynchronous functions; receive_line returns the result of
There is a fast-check-only text queue distributed by the CDC reader. Only one client can run at a time for the same connection.
Before the call, the subscription and device identity verification are completed by the connection owner. The explicit request_id can be used for distribution by ID.
\"Cancel host wait\" does not equal canceling device operations; devices will still conclude according to their own deadlines.
--stdio mode is used for the owner to use pipe connections: stdout for writing requests, stdin for receiving responses, and stderr for summarization.
"""
import argparse
import asyncio
import json
import math
import secrets
import sys
import time

CASES = ("display", "rx", "pcm", "input", "speaker", "pogo")
LIMITS = (10000, 8000, 10000, 6000, 4000, 15000)
PREFIX = "SVDBG:SMOKE "


def selection_mask(selection):
    if selection == "all":
        return 31
    if selection == "all_pogo":
        return 63
    if selection not in CASES:
        raise ValueError("unknown smoke selection")
    return 1 << CASES.index(selection)


def integer(value, low=0, high=0xFFFFFFFF):
    return type(value) is int and low <= value <= high


def validate_case(message, selected):
    status = message.get("status")
    code = message.get("code")
    if not integer(code, -0x80000000, 0x7FFFFFFF):
        raise ValueError("invalid component error code")
    if not selected:
        if status != "NOT_SELECTED" or code != 0 or type(message.get("count")) is not int or message["count"] != 0 or type(message.get("expected")) is not int or message["expected"] != 0:
            raise ValueError("unrequested check was executed")
        return
    if status not in {"PASS", "FAIL", "TIMEOUT", "BUSY", "BLOCKED_V6", "UNSUPPORTED", "NOT_RUN"}:
        raise ValueError("invalid check status")
    if status != "PASS":
        if code == 0:
            raise ValueError("failed check claims ESP_OK")
        return
    if code != 0 or type(message.get("cleanup")) is not int or message["cleanup"] != 0:
        raise ValueError("PASS with component or cleanup error")
    name = message["case"]
    expected = {"display": 5, "rx": 1, "pcm": 2, "input": 8, "speaker": 1600, "pogo": 1}[name]
    if type(message.get("count")) is not int or message["count"] != expected or type(message.get("expected")) is not int or message["expected"] != expected:
        raise ValueError("incorrect observed count")
    if name == "display":
        before, after = message.get("fence"), message.get("submission")
        if not integer(before, high=0xFFFFFFFFFFFFFFFF) or not integer(after, high=0xFFFFFFFFFFFFFFFF) or after <= before:
            raise ValueError("no fresh display submission")
    elif name in {"rx", "pcm", "input", "pogo"}:
        first, last = message.get("first"), message.get("last")
        if not integer(message.get("epoch"), 0 if name == "pogo" else 1) or not integer(first) or not integer(last):
            raise ValueError("missing epoch or sequence evidence")
        if name == "pcm":
            delta = (last - first) & 0xFFFFFFFF
            level = message.get("level")
            if not 0 < delta < 0x80000000 or type(level) not in (int, float) or not math.isfinite(level) or not 0 <= level <= 1:
                raise ValueError("invalid PCM progression or level")
        elif name == "input" and (first, last) != (1, 8):
            raise ValueError("incomplete input replay")
        elif name in {"rx", "pogo"} and not (0 < first == last <= 255):
            raise ValueError("missing correlated reply")
        if name == "pogo" and not integer(message.get("probe_id"), 3):
            raise ValueError("missing local PING request identity")


async def run(send_line, receive_line, selection="all", request_id=None, *, clock=time.monotonic):
    started = clock()
    mask = selection_mask(selection)
    if request_id is None:
        request_id = secrets.randbelow(0xFFFFFFFF) + 1
    if not integer(request_id, 1):
        raise ValueError("request_id must be a nonzero uint32")
    budget_ms = sum(limit for i, limit in enumerate(LIMITS) if mask & (1 << i)) + 7000
    end = started + budget_ms / 1000
    accepted = False
    records = {}
    report = {"id": request_id, "selection": selection, "budget_ms": budget_ms, "pass": False}
    try:
        # The first 5 seconds include the transmission from the host and the acceptance at the board side. No further commands will be sent after that.
        await asyncio.wait_for(send_line(f"SVDBG:SMOKE {request_id} {selection}\n"), 5)
        while True:
            deadline = end if accepted else min(end, started + 5)
            remaining = deadline - clock()
            if remaining <= 0:
                raise asyncio.TimeoutError
            line = await asyncio.wait_for(receive_line(), remaining)
            if clock() >= deadline:
                raise asyncio.TimeoutError
            if not line:
                raise ConnectionError("connection owner closed the reply stream")
            if not line.startswith(PREFIX):
                continue
            message = json.loads(line[len(PREFIX):])
            if not isinstance(message, dict):
                raise ValueError("smoke reply must be an object")
            if type(message.get("id")) is not int or message["id"] != request_id:
                continue
            event = message.get("event")
            if event == "rejected":
                if accepted or not integer(message.get("code"), -0x80000000, 0x7FFFFFFF) or message["code"] == 0:
                    raise ValueError("invalid rejection")
                report.update(status="REJECTED", code=message["code"])
                break
            if event == "accepted":
                if accepted or type(message.get("mask")) is not int or message["mask"] != mask or message.get("budget_ms") != budget_ms:
                    raise ValueError("invalid acceptance")
                accepted = True
                continue
            if not accepted:
                raise ValueError("result arrived before acceptance")
            if event == "case":
                index = len(records)
                if index >= len(CASES) or message.get("case") != CASES[index]:
                    raise ValueError("duplicate, missing or out-of-order check")
                validate_case(message, bool(mask & (1 << index)))
                records[CASES[index]] = message
                continue
            if event != "done" or len(records) != len(CASES):
                raise ValueError("missing check results or unknown event")
            if type(message.get("pass")) is not bool or type(message.get("cleanup_pending")) is not bool:
                raise ValueError("invalid final status")
            device_budget = budget_ms - 5000
            if not integer(message.get("elapsed_ms"), high=device_budget):
                raise ValueError("device exceeded its round budget")
            complete = all(records[name]["status"] == "PASS" for i, name in enumerate(CASES) if mask & (1 << i))
            complete = complete and not message["cleanup_pending"]
            if message["pass"] != complete:
                raise ValueError("final status contradicts check evidence")
            report.update(status="COMPLETE", **{"pass": complete}, cleanup_pending=message["cleanup_pending"], device_elapsed_ms=message["elapsed_ms"])
            break
    except asyncio.TimeoutError:
        report.update(status="TIMEOUT", error="acceptance or round deadline expired")
    except (ConnectionError, OSError) as error:
        report.update(status="DISCONNECTED", error=str(error))
    except (ValueError, TypeError) as error:
        report.update(status="PROTOCOL_ERROR", error=str(error))
    for i, name in enumerate(CASES):
        records.setdefault(name, {"case": name, "status": "NOT_RUN" if mask & (1 << i) else "NOT_SELECTED"})
    report["cases"] = [records[name] for name in CASES]
    report["elapsed_ms"] = round((clock() - started) * 1000)
    return report


async def stdio(selection):
    loop = asyncio.get_running_loop()
    reader = asyncio.StreamReader()
    pipe, _ = await loop.connect_read_pipe(lambda: asyncio.StreamReaderProtocol(reader), sys.stdin)
    async def send(line):
        sys.stdout.write(line)
        sys.stdout.flush()
    async def receive():
        return (await reader.readline()).decode("utf-8")
    try:
        return await run(send, receive, selection)
    finally:
        pipe.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stdio", action="store_true", help="Transfer stdin/stdout through the existing connection owner; do not access USB directly.")
    parser.add_argument("--case", choices=("all", "all_pogo", *CASES), default="all")
    args = parser.parse_args()
    if not args.stdio:
        parser.error("use --stdio through the existing connection owner, or import run(send_line, receive_line)")
    report = asyncio.run(stdio(args.case))
    print(json.dumps(report, ensure_ascii=False), file=sys.stderr)
    return 0 if report["pass"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
