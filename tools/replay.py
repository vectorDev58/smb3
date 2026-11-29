#!/usr/bin/env python3
"""Convert a text FCEUX FM2 input movie into a NESRecomp input schedule."""
import argparse
from pathlib import Path


def convert_fm2(text, offset=0):
    headers = {}
    schedule = []
    previous = [None, None]
    frame = 0
    buttons = ("RIGHT", "LEFT", "DOWN", "UP", "START", "SELECT", "B", "A")
    for line in text.splitlines():
        if not line.startswith("|"):
            key, _, value = line.partition(" ")
            headers[key] = value
            continue
        if headers.get("version") != "3" or headers.get("palFlag", "0") != "0":
            raise ValueError("A text FM2, version 3, NTSC, is required.")
        if headers.get("fourscore", "0") != "0" or "savestate" in headers:
            raise ValueError("Only two controllers and a cold boot are supported.")
        fields = line.split("|")
        if len(fields) < 5 or fields[1] != "0":
            raise ValueError("Resets and console commands in the movie are not supported.")
        for port, pad in enumerate(fields[2:4]):
            if pad == "" and headers.get(f"port{port}", "0") == "0":
                pad = "........"
            if len(pad) != 8 or any(c not in (".", expected) for c, expected in zip(pad, "RLDUTSBA")):
                raise ValueError(f"Invalid controller input in frame {frame}.")
            if pad != previous[port]:
                held = "+".join(name for char, name in zip(pad, buttons) if char != ".") or "NONE"
                if frame + offset < 0:
                    if held != "NONE":
                        raise ValueError("The offset drops inputs from the movie.")
                else:
                    schedule.append(f"{frame + offset} {port + 1}:{held}")
                previous[port] = pad
        frame += 1
    if not frame:
        raise ValueError("The movie contains no frames.")
    return "\n".join(schedule) + "\n", frame, headers


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("movie", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--offset", type=int, default=0)
    args = parser.parse_args()
    schedule, frames, _ = convert_fm2(args.movie.read_text(encoding="latin-1"), args.offset)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(schedule, encoding="ascii")
    print(f"{frames} frames; inputs written to {args.output}")


if __name__ == "__main__":
    main()
