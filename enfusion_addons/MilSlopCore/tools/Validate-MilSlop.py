"""Validate the world open in Workbench Edit mode without starting or saving it.

Uses the same checks as Plugins > Mil Slop > Validate Server Startup.
Workbench's local Net API must be enabled. Outputs JSON; exits 0 for a pass,
1 for validation errors, or 2 for a connection/protocol failure.
"""
import argparse
import json
import math
import socket
import sys


def call(port, timeout, function):
    def send(sock, value):
        payload = value.encode("utf-8")
        sock.sendall(len(payload).to_bytes(4, "little") + payload)

    def exact(sock, count):
        result = bytearray()
        while len(result) < count:
            chunk = sock.recv(count - len(result))
            if not chunk:
                raise ConnectionError("Workbench closed the connection")
            result.extend(chunk)
        return result

    def receive(sock):
        size = int.from_bytes(exact(sock, 4), "little")
        return exact(sock, size).decode("utf-8")

    with socket.create_connection(("127.0.0.1", port), timeout=timeout) as sock:
        sock.sendall((1).to_bytes(4, "little"))
        send(sock, "ValidateMilSlop")
        send(sock, "JsonRPC")
        send(sock, json.dumps({"APIFunc": function}))
        error = receive(sock)
        content = receive(sock)
    if error != "Ok":
        raise RuntimeError(f"Net API error {error}: {content}")
    return json.loads(content)


def validate(port, timeout):
    ready = call(port, timeout, "IsWorldEditorRunning")
    if not isinstance(ready, dict) or ready.get("IsRunning") is not True or ready.get("ScriptsCompiled") is not True:
        raise RuntimeError("World Editor must be running with successfully compiled scripts")
    report = call(port, timeout, "MS_ValidateStartup")
    if not isinstance(report, dict) or report.get("status") not in ("passed", "failed"):
        raise ValueError(f"Unexpected Workbench response: {report}")
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=int, default=5775, help="Workbench Net API port (5775)")
    parser.add_argument("--timeout", type=float, default=120, help="response timeout in seconds (120)")
    args = parser.parse_args()
    if not 1 <= args.port <= 65535 or not math.isfinite(args.timeout) or args.timeout <= 0:
        parser.error("port must be 1-65535 and timeout must be finite and positive")
    try:
        report = validate(args.port, args.timeout)
    except (OSError, RuntimeError, ValueError) as error:
        print(json.dumps({"status": "unavailable", "errors": [str(error)]}, indent=2))
        return 2
    print(json.dumps(report, indent=2))
    return 0 if report["status"] == "passed" else 1


if __name__ == "__main__":
    sys.exit(main())
