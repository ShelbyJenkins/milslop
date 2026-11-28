"""Loopback UDP relays for local clients; record byte counts, never packet contents."""
import argparse
import csv
import json
from pathlib import Path
import selectors
import socket
import time


def relay(directory, server_port, clients):
    sockets = []
    totals = {str(i): dict(upload_bytes=0, download_bytes=0, upload_packets=0, download_packets=0)
              for i in range(1, clients + 1)}
    measured_at = None
    measured_epoch = None
    last = time.monotonic()
    counters = {}
    try:
        with selectors.DefaultSelector() as selector, (directory / 'traffic.csv').open('w', newline='') as output:
            writer = csv.writer(output)
            writer.writerow(['epoch', 'seconds', 'client', 'direction', 'payload_bytes', 'packets', 'measured'])
            ports = []
            for i in range(1, clients + 1):
                pair = []
                for _ in range(2):
                    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
                    sockets.append(sock)
                    sock.bind(('127.0.0.1', 0))
                    sock.setblocking(False)
                    sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 4194304)
                    if hasattr(socket, 'SIO_UDP_CONNRESET'):
                        sock.ioctl(socket.SIO_UDP_CONNRESET, False)
                    pair.append(sock)
                front, back = pair
                peer = [None]
                selector.register(front, selectors.EVENT_READ, (i, 'upload', back, peer))
                selector.register(back, selectors.EVENT_READ, (i, 'download', front, peer))
                ports.append(front.getsockname()[1])
                counters[i] = {'upload': [0, 0], 'download': [0, 0]}
            ready = directory / 'traffic-ready.tmp'
            ready.write_text(json.dumps(ports))
            ready.replace(directory / 'traffic-ready.json')
            while True:
                for key, _ in selector.select(0.05):
                    try:
                        data, address = key.fileobj.recvfrom(65535)
                    except (BlockingIOError, ConnectionResetError):
                        continue
                    i, direction, destination, peer = key.data
                    if direction == 'upload':
                        if peer[0] is None:
                            peer[0] = address
                        if address != peer[0]:
                            continue
                        target = ('127.0.0.1', server_port)
                    else:
                        if address != ('127.0.0.1', server_port) or peer[0] is None:
                            continue
                        target = peer[0]
                    destination.sendto(data, target)
                    counters[i][direction][0] += len(data)
                    counters[i][direction][1] += 1
                    if measured_at is not None:
                        totals[str(i)][direction + '_bytes'] += len(data)
                        totals[str(i)][direction + '_packets'] += 1
                now = time.monotonic()
                stopping = (directory / 'traffic.stop').exists()
                starting = measured_at is None and (directory / 'traffic.measure').exists()
                if now - last >= 1 or stopping or starting:
                    for i, directions in counters.items():
                        for direction, values in directions.items():
                            writer.writerow([time.time(), now - last, i, direction, *values, measured_at is not None])
                            values[:] = [0, 0]
                    output.flush()
                    last = now
                if starting:
                    measured_at = now
                    measured_epoch = time.time()
                if stopping:
                    duration = now - measured_at if measured_at is not None else 0
                    result = {'seconds': duration, 'clients': totals,
                              'window': 'all clients recording until runner shutdown; excludes initial loading'}
                    for values in totals.values():
                        for direction in ('upload', 'download'):
                            values[direction + '_payload_kBps'] = values[direction + '_bytes'] / duration / 1000 if duration else None
                    result['server_upload_payload_kBps'] = sum(v['download_bytes'] for v in totals.values()) / duration / 1000 if duration else None
                    result['server_download_payload_kBps'] = sum(v['upload_bytes'] for v in totals.values()) / duration / 1000 if duration else None
                    cpu_path = directory / 'cpu.csv'
                    if cpu_path.exists() and measured_epoch is not None:
                        machines = {}
                        with cpu_path.open() as source:
                            for row in csv.DictReader(source):
                                if float(row['epoch']) >= measured_epoch:
                                    machines.setdefault(row['machine'], []).append(row)
                        result['cpu'] = {}
                        for machine, rows in machines.items():
                            span = float(rows[-1]['epoch']) - float(rows[0]['epoch'])
                            if span > 0:
                                result['cpu'][machine] = {
                                    'seconds': span,
                                    'average_cores': (float(rows[-1]['cpu_seconds']) - float(rows[0]['cpu_seconds'])) / span,
                                    'peak_working_set_bytes': max(int(row['working_set_bytes']) for row in rows)}
                    (directory / 'traffic-summary.json').write_text(json.dumps(result, indent=2))
                    return
    finally:
        for sock in sockets:
            sock.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory', type=Path)
    parser.add_argument('--server-port', type=int, required=True)
    parser.add_argument('--clients', type=int, choices=range(1, 5), required=True)
    args = parser.parse_args()
    try:
        relay(args.directory, args.server_port, args.clients)
    except Exception as error:
        (args.directory / 'traffic-error.txt').write_text(str(error))
        raise


if __name__ == '__main__':
    main()
