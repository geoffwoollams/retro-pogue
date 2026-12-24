#!/usr/bin/env python3
"""Wants the place of the copies of retro-pogue on this computer: taker.py SECONDS. It repeats each one's greetings to the others from
its own address, before they have heard the real one too, and passes on whatever they say to it. It makes up nothing of its own. Says how
many messages it had, of how many ports."""
import signal
import socket
import sys
import time

FIRST, PORTS = 47720, 16
signal.signal(signal.SIGTERM, lambda *_: globals().update(until=0))
until = time.monotonic() + float(sys.argv[1])
port = FIRST + PORTS - 1
mine = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
mine.bind(("", port))
mine.setblocking(False)
to_all, count = {}, 0


def say(data, to):
    try:
        mine.sendto(data, ("127.0.0.1", to))
    except OSError:
        pass


while time.monotonic() < until:
    try:
        while True:
            data, at = mine.recvfrom(4096)
            if at[1] == port or len(data) < 76:
                continue
            count += 1
            if data[10] == 1 and not any(data[68:76]):  # a greeting to all
                to_all[at[1]] = data
            for other in range(FIRST, port):
                if other != at[1]:
                    say(data, other)
    except OSError:
        pass
    for other in to_all:
        for to in range(FIRST, port):
            if other != to:
                say(to_all[other], to)
    time.sleep(0.001)
print(count, "messages heard, of", len(to_all), "ports")
