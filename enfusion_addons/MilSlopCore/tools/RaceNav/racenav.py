"""Race AI navigation helper. The procedure is in docs/Modes/Race/README.md.

Layer commands work on the one race track in a .layer file. Markers snap to the course line and the
<track>_AI## markers are renumbered in course order after every edit.
  points LAYER                  markers, and the course's turns over 25 degrees
  add LAYER X Z [--direct KMH]  add a marker at world X,Z (Direct at KMH with --direct); a marker within
                                3 m of course distance there is changed instead
  drop LAYER N [N ...]          remove markers <track>_AI<N>
  native LAYER N [N ...]        make markers <track>_AI<N> native
  at LAYER S [S ...]            world point and heading at course distances
  where LAYER X Z               course distance and offset of a world point
Run commands read a Run-RaceNav.ps1 run folder.
  summary RUN                   progress, off-line and slow stretches, orders, events, what the stuck car hit
  map RUN LAYER X0 Z0 X1 Z1     obstacles at bumper height from a -Grid run, with the course line
  objects RUN X0 Z0 X1 Z1       every solid object from a -Grid run in a box, plants, kerbs and gates included
"""
import math
import os
import re
import sys

DIRECT_KEYS = ("m_eNavigation", "m_eDirectControl", "m_fDirectSpeedKmh", "m_fDirectThrottlePercent")


class Block:
    def __init__(self, header, line, parent, kind):
        self.header, self.line, self.parent, self.kind = header, line, parent, kind
        self.end, self.coords, self.angles, self.children = None, (0.0, 0.0, 0.0), None, []
        words = header.split()
        self.cls = words[0] if words else ""
        self.name = words[1] if len(words) > 1 and words[1] != ":" else ""
        self.group = words[1] if self.cls == "$grp" else ""


def parse(lines):
    """Blocks of a layer: an entity's bare '{' block holds its child entities; other blocks are properties.
    Workbench saves same-class siblings in a '$grp Class : prefab' block whose entries are 'Name {' or '{'."""
    root = Block("", -1, None, "children")
    stack = [root]
    for i, raw in enumerate(lines):
        text = raw.strip()
        if text.endswith("{"):
            header = text[:-1].strip()
            top = stack[-1]
            if top.group:
                block = Block(header, i, top, "entity")
                block.cls, block.name = top.group, header
            else:
                kind = "children" if not header or header.startswith("$grp ") else ("entity" if top.kind == "children" else "property")
                block = Block(header, i, top, kind)
            top.children.append(block)
            stack.append(block)
        elif text.startswith("}"):
            stack.pop().end = i
        elif stack[-1].kind == "entity":
            m = re.match(r"(coords|angles) (\S+) (\S+) (\S+)$", text)
            if m:
                setattr(stack[-1], m[1], tuple(float(v) for v in m.group(2, 3, 4)))
    return root


def walk(block):
    for child in block.children:
        yield child
        yield from walk(child)


def child_entities(entity):
    boxes = [c for c in entity.children if c.kind == "children"]
    boxes += [g for b in boxes for g in b.children if g.group]
    return [e for b in boxes for e in b.children if e.kind == "entity"]


def origin(entity):
    x = y = z = 0.0
    while entity:
        if entity.kind == "entity":
            if entity.angles and any(abs(a) > 1e-6 for a in entity.angles):
                sys.exit(f"{entity.name or entity.cls} is rotated; racenav.py handles unrotated tracks only")
            x, y, z = x + entity.coords[0], y + entity.coords[1], z + entity.coords[2]
        entity = entity.parent
    return x, y, z


def num(v):
    return ("%.3f" % v).rstrip("0").rstrip(".")


class Track:
    def __init__(self, path):
        self.path = path
        raw = open(path, "rb").read().decode("utf-8")
        self.eol = "\r\n" if "\r\n" in raw else "\n"
        self.lines = raw.replace("\r\n", "\n").split("\n")
        root = parse(self.lines)
        tracks = [b for b in walk(root) if b.kind == "entity" and b.cls == "MS_RaceTrackEntity"]
        if len(tracks) != 1:
            sys.exit(f"{path}: expected one MS_RaceTrackEntity, found {len(tracks)}")
        track = tracks[0]
        self.prefix = track.name[:-6] if track.name.endswith("_Track") else track.name
        kids = child_entities(track)
        # As MS_RaceTrackEntity.GetCourseShape: its one child polyline, otherwise its own spline.
        lines_ = [k for k in kids if k.cls == "PolylineShapeEntity"]
        course = lines_[0] if len(lines_) == 1 else track
        cx, cy, cz = origin(course)
        points = next(p for p in course.children if p.kind == "property" and p.cls == "Points")
        self.C = []
        for i in range(points.line, points.end):
            m = re.match(r"\s*Position (\S+) (\S+) (\S+)", self.lines[i])
            if m:
                self.C.append((float(m[1]) + cx, float(m[2]) + cy, float(m[3]) + cz))
        self.D = [0.0]
        for a, b in zip(self.C, self.C[1:]):
            self.D.append(self.D[-1] + math.dist((a[0], a[2]), (b[0], b[2])))
        groups = [k for k in kids if k.cls == "MS_RaceNavigationGroupEntity"]
        if len(groups) != 1:
            sys.exit(f"{path}: expected one MS_RaceNavigationGroupEntity under {track.name}, found {len(groups)}")
        self.group = groups[0]
        box = next((c for c in self.group.children if c.kind == "children"), None)
        # The block whose entries are the markers: the group's child block, or its '$grp' block for them.
        self.box = next((g for g in (box.children if box else []) if g.group == "MS_RaceNavigationEntity"), box)
        if box and self.box is not box and any(b.cls == "MS_RaceNavigationEntity" for b in box.children):
            sys.exit(f"{self.group.name} holds markers both in and outside a $grp block; save the layer in Workbench first")
        self.markers = []
        for b in (self.box.children if self.box else []):
            if b.kind != "entity" or b.cls != "MS_RaceNavigationEntity":
                continue
            x, y, z = origin(b)
            body = self.lines[b.line + 1:b.end]
            self.markers.append({"s": self.project(x, z)[0], "x": x, "z": z, "name": b.name, "grouped": bool(self.box.group),
                                 "header": self.lines[b.line], "body": body, "indent": self.lines[b.line][:len(self.lines[b.line]) - len(self.lines[b.line].lstrip())]})
        self.markers.sort(key=lambda m: m["s"])

    def project(self, x, z):
        best = None
        for k in range(len(self.C) - 1):
            a, b = self.C[k], self.C[k + 1]
            dx, dz = b[0] - a[0], b[2] - a[2]
            l2 = dx * dx + dz * dz or 1e-9
            f = max(0.0, min(1.0, ((x - a[0]) * dx + (z - a[2]) * dz) / l2))
            d = math.hypot(x - a[0] - f * dx, z - a[2] - f * dz)
            if best is None or d < best[1]:
                best = (self.D[k] + f * math.sqrt(l2), d, (a[0] + f * dx, a[1] + f * (b[1] - a[1]), a[2] + f * dz))
        return best

    def at(self, s):
        k = max(i for i in range(len(self.D) - 1) if self.D[i] <= s or i == 0)
        a, b = self.C[k], self.C[k + 1]
        f = (s - self.D[k]) / ((self.D[k + 1] - self.D[k]) or 1e-9)
        return a[0] + f * (b[0] - a[0]), a[2] + f * (b[2] - a[2]), math.degrees(math.atan2(b[0] - a[0], b[2] - a[2]))

    def offset(self, x, z):
        return min(self.project_segment(k, x, z) for k in range(len(self.C) - 1))

    def project_segment(self, k, x, z):
        a, b = self.C[k], self.C[k + 1]
        dx, dz = b[0] - a[0], b[2] - a[2]
        f = max(0.0, min(1.0, ((x - a[0]) * dx + (z - a[2]) * dz) / (dx * dx + dz * dz or 1e-9)))
        return math.hypot(x - a[0] - f * dx, z - a[2] - f * dz)

    def number(self, marker):
        m = re.fullmatch(re.escape(self.prefix) + r"_AI0*(\d+)", marker["name"])
        return int(m[1]) if m else None

    def save(self):
        if not self.box:
            sys.exit(f"{self.group.name} has no child block to hold markers; add one marker in Workbench first")
        others = [l for c in self.box.children if c.kind != "entity" or c.cls != "MS_RaceNavigationEntity" for l in self.lines[c.line:c.end + 1]]
        out, n = [], 0
        self.markers.sort(key=lambda m: m["s"])
        for m in self.markers:
            if m["name"] is None or self.number(m) is not None:
                n += 1
                m["name"] = f"{self.prefix}_AI{n:02d}"
            if m["grouped"]:
                header = m["indent"] + (m["name"] + " {" if m["name"] else "{")
            else:
                header = re.sub(r"^(\s*MS_RaceNavigationEntity )\S+", lambda g: g[1] + m["name"], m["header"])
            out += [header] + m["body"] + [m["indent"] + "}"]
        lines = self.lines[:self.box.line + 1] + others + out + self.lines[self.box.end:]
        if sum(l.rstrip().endswith("{") for l in lines) != sum(l.strip().startswith("}") for l in lines):
            sys.exit("unbalanced braces; nothing written")
        open(self.path, "wb").write(self.eol.join(lines).encode("utf-8"))

    def describe(self, m):
        body = "\n".join(m["body"])
        kind = "N" if "m_eNavigation DIRECT" not in body else "D" + (re.search(r"m_fDirectSpeedKmh (\S+)", body) or [0, "20"])[1]
        test = "  test start" if re.search(r"m_bTestStart 1", body) else ""
        return f"{m['s']:7.0f}  {m['name']:<32} {kind:<5} ({m['x']:.0f},{m['z']:.0f}){test}"


def cmd_points(track):
    rows = [(m["s"], track.describe(m)) for m in track.markers]
    for k in range(1, len(track.C) - 1):
        a, b, c = track.C[k - 1], track.C[k], track.C[k + 1]
        turn = math.degrees((math.atan2(c[0] - b[0], c[2] - b[2]) - math.atan2(b[0] - a[0], b[2] - a[2]) + math.pi) % (2 * math.pi) - math.pi)
        if abs(turn) > 25:
            rows.append((track.D[k], f"{track.D[k]:7.0f}  {'':32} turn {'right' if turn > 0 else 'left'} {abs(turn):.0f} deg at ({b[0]:.0f},{b[2]:.0f})"))
    for _s, text in sorted(rows):
        print(text)
    print(f"course {track.D[-1]:.0f} m, {len(track.markers)} markers")


def cmd_add(track, x, z, kmh):
    s, d, p = track.project(x, z)
    gx, gy, gz = origin(track.group)
    lines = []
    if kmh is not None:
        lines = ["m_eNavigation DIRECT", "m_eDirectControl SPEED", f"m_fDirectSpeedKmh {kmh:g}"]
    near = [m for m in track.markers if abs(m["s"] - s) < 3]
    if near:
        m = near[0]
        pad = m["indent"] + " "
        m["body"] = [l for l in m["body"] if l.split()[:1] and l.split()[0] not in DIRECT_KEYS] + [pad + l for l in lines]
        print(f"changed {m['name']} at s={m['s']:.0f} to " + (f"Direct {kmh:g} km/h" if lines else "native"))
    else:
        template = track.markers[0] if track.markers else None
        indent = template["indent"] if template else track.lines[track.box.line][:len(track.lines[track.box.line]) - len(track.lines[track.box.line].lstrip())] + " "
        header = template["header"] if template else indent + 'MS_RaceNavigationEntity X : "{40E88F3ED7D54CB8}Prefabs/Authoring/MS_RaceNavigation.et" {'
        body = [f"{indent} coords {num(p[0] - gx)} {num(p[1] - gy)} {num(p[2] - gz)}"] + [f"{indent} {l}" for l in lines]
        track.markers.append({"s": s, "x": p[0], "z": p[2], "name": None, "grouped": bool(track.box.group),
                              "header": header, "body": body, "indent": indent})
        print(f"added {'Direct %g km/h' % kmh if lines else 'native'} marker at s={s:.0f} ({p[0]:.1f},{p[2]:.1f}), {d:.1f} m from the given point")
    track.save()
    added = next(m for m in track.markers if abs(m["s"] - s) < 3)
    print("as", added["name"])


def cmd_edit(track, op, numbers):
    picked = [m for m in track.markers if track.number(m) in numbers]
    if len(picked) != len(numbers):
        sys.exit(f"no marker {sorted(numbers - {track.number(m) for m in picked})}")
    for m in picked:
        if op == "drop":
            track.markers.remove(m)
        else:
            m["body"] = [l for l in m["body"] if not (l.split()[:1] and l.split()[0] in DIRECT_KEYS)]
    track.save()
    print(op, ", ".join(m["name"] for m in picked), "->", len(track.markers), "markers")


def run_lines(run):
    log = run if os.path.isfile(run) else os.path.join(run, "console.log")
    return [l for l in open(log, encoding="utf-8", errors="replace").read().splitlines()]


def fields(line):
    return dict(re.findall(r"(\w+)=(\S*)", line[line.index("RACENAV"):]))


def cmd_summary(run):
    lines = run_lines(run)
    cars, paths, handoffs, events, near = {}, {}, {}, [], []
    last_t = 0.0
    for line in lines:
        if "RACENAV event=car " in line:
            f = fields(line)
            last_t = float(f["t"])
            cars.setdefault(f["racer"], []).append((last_t, float(f["x"]), float(f["z"]), float(f["s"]), float(f["off"]), int(f["order"]), float(f["kmh"]), f["finished"] == "1"))
        elif "RACENAV event=path " in line:
            f = fields(line)
            paths[f["racer"]] = (f["order"], f["points"])
        elif "RACENAV event=direct_to_native " in line:
            handoffs[fields(line)["racer"]] = line.split("event=direct_to_native ", 1)[1]
        elif "RACENAV event=near " in line:
            f = fields(line)
            if "RV_RuntimeBoundary" in f["prefab"]:
                continue
            lo, hi = [v.strip("<>").split(",") for v in (f["min"], f["max"])]
            near.append(f"  {os.path.basename(f['prefab']) or f['class']:<44} x {float(lo[0]):.1f}-{float(hi[0]):.1f} z {float(lo[2]):.1f}-{float(hi[2]):.1f}"
                        + ("" if f["physics"] == "1" else " (dynamic)" if f["physics"] == "2" else " (no collision)"))
        else:
            m = re.search(r"(RACENAV event=(?:stuck|done).*|MS_RACE event=\S+.*|RV_WALL_DEATH.*|MOTORPOOL_AI event=\S+.*"
                          r"|MP_NAVIGATION vehicle=\S* event=(?:direct_recovery|handover_after_failed_move)\S*.*)", line)
            if m:
                events.append(f"  t~{last_t:.0f}s {m[1][:160]}")
    for racer, rows in cars.items():
        best = max(rows, key=lambda r: r[3])
        print(f"racer {racer}: furthest s={best[3]:.0f} at t={best[0]:.0f}s ({best[1]:.0f},{best[2]:.0f}); last t={rows[-1][0]:.0f}s s={rows[-1][3]:.0f} finished={int(rows[-1][7])}")
        stretch = []
        for r in rows + [None]:
            if r and r[4] > 10 and (not stretch or r[0] - stretch[-1][0] <= 2.5):
                stretch.append(r)
                continue
            if stretch:
                w = max(stretch, key=lambda v: v[4])
                print(f"  off the line: t={stretch[0][0]:.0f}-{stretch[-1][0]:.0f}s s={stretch[0][3]:.0f}-{stretch[-1][3]:.0f}, worst {w[4]:.0f} m at ({w[1]:.0f},{w[2]:.0f}), heading for marker {w[5] + 1}")
            stretch = [r] if r and r[4] > 10 else []
        slow = None
        for r in rows + [None]:
            if r and r[6] < 8 and r[0] > 10 and not r[7]:
                slow = slow or r
                continue
            end = r or rows[-1]
            if slow and end[0] - slow[0] >= 3:
                print(f"  slow: t={slow[0]:.0f}-{end[0]:.0f}s at ({slow[1]:.0f},{slow[2]:.0f}) s={slow[3]:.0f}, heading for marker {slow[5] + 1}")
            slow = None
        changes = [f"{a[5] + 1}->{b[5] + 1} at s={b[3]:.0f}" for a, b in zip(rows, rows[1:]) if a[5] != b[5]]
        print("  marker changes:", "; ".join(changes) or "none")
        if racer in paths:
            print(f"  last engine path (heading for marker {int(paths[racer][0]) + 1}): {paths[racer][1][:300]}")
        if racer in handoffs:
            print(f"  last Direct-to-Native handoff: {handoffs[racer]}")
    print("events:")
    print("\n".join(events[:40]))
    if near:
        print("near the stuck car:")
        print("\n".join(near))


def grid_cells(lines):
    origin_, names, cells = None, {}, {}
    for line in lines:
        if "RACENAV event=grid " in line:
            origin_ = tuple(int(v) for v in fields(line)["origin"].split(","))
        elif "RACENAV event=grid_entity " in line:
            f = fields(line)
            names[f["id"]] = os.path.basename(f["prefab"]) or f["class"]
        elif "RACENAV event=grid_cells " in line:
            f = fields(line)
            for c in f["cells"].strip(";").split(";"):
                i, j = c.split(",")
                cells[(int(i), int(j))] = f["id"]
    if origin_ is None:
        sys.exit("no obstacle grid in this run; race with -Grid")
    return origin_, names, cells


def cmd_map(run, track, x0, z0, x1, z1):
    (gx, gz), names, cells = grid_cells(run_lines(run))
    step = 1 if x1 - x0 <= 120 else 2
    legend = {}
    print(f"x {x0:.0f}..{x1:.0f} left to right, z {z1:.0f} (top) to {z0:.0f}, {step} m cells; '+' course line, '.' clear, ' ' not scanned")
    z = z1
    while z >= z0:
        row = ""
        for x in range(int(x0), int(x1) + 1, step):
            hit = [cells[(xx - gx, zz - gz)] for xx in range(x, x + step) for zz in range(int(z), int(z) + step) if (xx - gx, zz - gz) in cells]
            if hit:
                name = names.get(hit[0], "?")
                row += legend.setdefault(name, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789#"[min(len(legend), 62)])
                continue
            d = track.offset(x + step / 2, z + step / 2)
            row += "+" if d < 0.71 * step else "." if d <= 22 else " "
        print(f"{z:.0f} {row}")
        z -= step
    for name, letter in legend.items():
        print(letter, name)


def cmd_objects(run, x0, z0, x1, z1):
    rows = []
    for line in run_lines(run):
        if "RACENAV event=object " not in line:
            continue
        f = fields(line)
        (ax, az), (bx, bz) = [tuple(float(v) for v in f[k].split(",")) for k in ("min", "max")]
        if bx >= x0 and ax <= x1 and bz >= z0 and az <= z1:
            rows.append((az, ax, f"x {ax:.1f}-{bx:.1f} z {az:.1f}-{bz:.1f} {f['class']} {os.path.basename(f['prefab'])}"))
    if not rows and not any("RACENAV event=objects_done" in l for l in run_lines(run)):
        sys.exit("no object list in this run; race with -Grid")
    for _z, _x, text in sorted(rows):
        print(text)


def main(argv):
    if len(argv) < 2 or argv[0] in ("-h", "--help"):
        sys.exit(__doc__)
    cmd, args = argv[0], argv[1:]
    if cmd == "summary":
        return cmd_summary(args[0])
    if cmd == "objects":
        return cmd_objects(args[0], *map(float, args[1:5]))
    if cmd == "map":
        return cmd_map(args[0], Track(args[1]), *map(float, args[2:6]))
    track = Track(args[0])
    if cmd == "points":
        cmd_points(track)
    elif cmd == "add":
        kmh = float(args[args.index("--direct") + 1]) if "--direct" in args else None
        rest = [a for i, a in enumerate(args[1:], 1) if a != "--direct" and (i < 2 or args[i - 1] != "--direct")]
        cmd_add(track, float(rest[0]), float(rest[1]), kmh)
    elif cmd in ("drop", "native"):
        cmd_edit(track, cmd, {int(a) for a in args[1:]})
    elif cmd == "at":
        for s in args[1:]:
            x, z, h = track.at(float(s))
            print(f"s={float(s):.0f}: ({x:.1f},{z:.1f}) heading {h:.0f}")
    elif cmd == "where":
        s, d, _p = track.project(float(args[1]), float(args[2]))
        print(f"({float(args[1]):.1f},{float(args[2]):.1f}): s={s:.0f}, {d:.1f} m off the course line")
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main(sys.argv[1:])
