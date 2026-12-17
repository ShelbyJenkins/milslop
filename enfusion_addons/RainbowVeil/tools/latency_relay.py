# UDP relay for one game client: delays every packet by the given milliseconds
# in each direction. The engine has no simulated latency of its own.
# latency_relay.py <listen port> <server host> <server port> <delay ms>
import ctypes, heapq, socket, sys, threading, time

listen = int(sys.argv[1])
server = (sys.argv[2], int(sys.argv[3]))
delay = float(sys.argv[4]) / 1000.0
ctypes.windll.winmm.timeBeginPeriod(1)
front = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
front.bind(('127.0.0.1', listen))
back = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
back.bind(('0.0.0.0', 0))
queue, lock, state = [], threading.Lock(), {'client': None, 'sequence': 0}


def receive(sock, upstream):
    while True:
        try:
            data, address = sock.recvfrom(65535)
        except OSError:
            continue
        with lock:
            if upstream:
                state['client'] = address
            heapq.heappush(queue, (time.perf_counter() + delay, state['sequence'], upstream, data))
            state['sequence'] += 1


threading.Thread(target=receive, args=(front, True), daemon=True).start()
threading.Thread(target=receive, args=(back, False), daemon=True).start()
print('relay listening', flush=True)
while True:
    now, due = time.perf_counter(), []
    with lock:
        while queue and queue[0][0] <= now:
            due.append(heapq.heappop(queue))
    for _, _, upstream, data in due:
        try:
            if upstream:
                back.sendto(data, server)
            elif state['client']:
                front.sendto(data, state['client'])
        except OSError:
            pass
    time.sleep(0.0005)
