"""Suite resource discovery, boat configuration and Enfusion text readers.

CLI tools share these readers so project boundaries and prefab inheritance have one owner.
"""

import json
import re
from pathlib import Path

#: The Catalina Boat Mixer suite, the directory above tools.
SUITE = Path(__file__).resolve().parent.parent
_milslop = SUITE.parent.parent
WORKSPACE = (_milslop.parent if _milslop.name == "milslop"
             and (_milslop.parent / "EnfusionMods/tools/ArmaArcade-Projects.ps1").is_file()
             else _milslop)
ADDONS = sorted({project.parent for project in WORKSPACE.rglob("*.gproj")
                 if not {"vendor", ".git", ".claude", ".codex-build", "tools", "docs", "enfusion_tools"}
                 .intersection(project.relative_to(WORKSPACE).parts)})
PROBE = "CBM_TrialProbeComponent"
RESERVE = "CBM_ReserveBuoyancyComponent"
HELM = "CBM_HelmComponent"
RESERVE_READBACK = {"Enabled": "enabled", "m_fGain": "gain", "m_fDamping": "damping", "m_fStationCap": "station_cap",
                    "m_fWaterMotion": "water_motion", "m_bWaterPlane": "water_plane", "m_fDisplacement": "displacement"}
RESERVE_FIELDS = tuple(RESERVE_READBACK)
BUOYANCY = "SCR_VehicleBuoyancyComponent"
#: What a boat carries where no prefab in the suite authors a value: the native defaults,
#: under the vanilla Wheeled_Base.et's Buoyancy and linear drag.
INHERITED = {"RigidBody": {"CenterOfMass": "0 0 0", "LinearDamping": "0.01"},
             BUOYANCY: {"Buoyancy": "0.5", "BuoyancyApplyDistanceScale": "0.8", "BuoyancyDepthOffset": "0",
                        "HydrodynamicScaleLinear": "4 4 4", "HydrodynamicScaleAngular": "1 1 1",
                         "UseBoundingBox": "1", "BoundingBoxScale": "0.8 0.7 0.9", "BoundingBoxOffset": "0 0 0"}}
HEADER_TOKEN = re.compile(r'"[^"]*"|:|[^\s:"]+')

class Block:
    """One braced block of Enfusion text data, as .et, .layer and .ent files hold them: its
    header tokens, the attribute lines directly inside it by name, its child blocks in order, and
    the indices of its first and last lines."""

    def __init__(self, header, first):
        self.header = header
        self.first = first
        self.last = first
        self.attributes = {}
        self.lines = []
        self.children = []

    @property
    def kind(self):
        return self.header[0] if self.header else ""

    @property
    def id(self):
        """The ID of a nested object, "{ID}" after its class, or the ID line of a prefab root."""
        if len(self.header) > 1 and self.header[1].startswith('"{'):
            return self.header[1].strip('"{}')
        return self.attributes.get("ID", "").strip('"')

    @property
    def name(self):
        """The entity name after the class, or empty."""
        if len(self.header) > 1 and not self.header[1].startswith('"') and self.header[1] != ":":
            return self.header[1]
        return ""

    @property
    def ancestor(self):
        """The resource after the colon, as written without its quotes, or empty."""
        return self.header[self.header.index(":") + 1].strip('"') if ":" in self.header[:-1] else ""

    def child(self, kind):
        return next((block for block in self.children if block.kind == kind), None)

    def component(self, kind):
        components = self.child("components")
        return components.child(kind) if components else None


def read_blocks(lines):
    """The top-level blocks of Enfusion text given as its lines. Every block opens with a line
    containing { and closes with }, including compact blocks on one line. Quoted braces are
    resource names and IDs, not block delimiters. Source indices remain the original lines."""
    roots, stack = [], []
    for index, line in enumerate(lines):
        pending = ""
        for token in re.findall(r'"(?:\\.|[^"\\])*"|[{}]|[^{}"]+', line):
            if token not in ("{", "}"):
                pending += token
                continue
            text = pending.strip()
            pending = ""
            if token == "{":
                block = Block(HEADER_TOKEN.findall(text), index)
                (stack[-1].children if stack else roots).append(block)
                stack.append(block)
            else:
                assert stack, f"line {index + 1}: }} closes no block"
                if text:
                    stack[-1].lines.append(text)
                    name, _, value = text.partition(" ")
                    stack[-1].attributes[name] = value.strip()
                stack.pop().last = index
        text = pending.strip()
        if text and stack:
            stack[-1].lines.append(text)
            name, _, value = text.partition(" ")
            stack[-1].attributes[name] = value.strip()
    assert not stack, "a block is not closed"
    return roots


def read_file(path):
    roots = read_blocks(path.read_text(encoding="utf-8").splitlines())
    for root in roots:
        root.path = path
    return roots


def resource_path(resource):
    """The suite file a resource name such as {GUID}Prefabs/X.et, or its path alone, names, or None
    when it lies in the base game or a mod outside the suite. A path several add-ons hold resolves
    to the one every other depends on, the original their overrides patch; any other repeat exits."""
    relative = re.sub(r"^\{\w+\}", "", resource.strip('"'))
    found = [addon for addon in ADDONS if (addon / relative).is_file()]
    if len(found) > 1:
        originals = [addon for addon in found if all(other == addon or addon_depends(other, addon) for other in found)]
        if len(originals) != 1:
            raise SystemExit(f"{relative} lies in more than one add-on of the suite: " + ", ".join((addon / relative).as_posix() for addon in found) + ".")
        found = originals
    return found[0] / relative if found else None


def addon_depends(addon, other):
    """Whether a suite add-on depends on another, directly or through its dependencies."""
    projects = {}
    for directory in ADDONS:
        text = next(directory.glob("*.gproj")).read_text(encoding="utf-8-sig")
        dependencies = re.search(r"Dependencies\s*\{([^}]*)\}", text)
        projects[directory] = (re.search(r'GUID\s+"(\w+)"', text).group(1),
                               set(re.findall(r'"(\w+)"', dependencies.group(1))) if dependencies else set())
    guids = {guid: directory for directory, (guid, _) in projects.items()}
    target, pending, seen = projects[other][0], list(projects[addon][1]), set()
    while pending:
        guid = pending.pop()
        if guid == target:
            return True
        if guid not in seen and guid in guids:
            seen.add(guid)
            pending.extend(projects[guids[guid]][1])
    return False


def owning_addon(config, config_path):
    """The directory of the suite's add-on that owns the boat or prop a config describes, the one
    its addon key names. Exits naming config_path, the config's file, when the key names none."""
    path = Path(config_path).resolve()
    homes = {addon: addon.parent if addon.name == "addon" else addon for addon in ADDONS}
    candidates = [addon for addon, home in homes.items() if home.name == config.get("addon")]
    nearby = [addon for addon in candidates if path.is_relative_to(homes[addon].parent)]
    candidates = nearby or candidates
    if len(candidates) != 1:
        raise SystemExit(f"{config_path} must name one owning addon; found {len(candidates)} for {config.get('addon')!r}.")
    return candidates[0]


def prefab_chain(root):
    """A root block followed by the roots of the suite prefabs it inherits, nearest first."""
    chain = [root]
    while chain[-1].ancestor:
        path = resource_path(chain[-1].ancestor)
        if not path:
            break
        chain.append(read_file(path)[0])
    return chain


def script_defaults(class_name):
    """Every [Attribute] default of a script class of the suite, by member name."""
    pattern = re.compile(r'\[Attribute\("([^"]*)"(?:(?!\[Attribute).)*?\)\]\s*[^;\n]*?\b(m_\w+)\s*;', re.S)
    for path in (path for addon in ADDONS for path in sorted((addon / "Scripts").rglob("*.c"))):
        text = path.read_text(encoding="utf-8")
        start = re.search(rf"^class {class_name}\b[^\n]*\n\{{", text, re.M)
        if start:
            end = re.search(r"^\}", text[start.end():], re.M)
            defaults = {name: default for default, name in pattern.findall(text[start.end():start.end() + end.start()])}
            if class_name == RESERVE:
                defaults["Enabled"] = "1"
            return defaults
    raise SystemExit(f"No script of the suite defines {class_name}.")


def script_enum(enum_name):
    """The member names of a script enum of the suite, in order."""
    for path in (path for addon in ADDONS for path in sorted((addon / "Scripts").rglob("*.c"))):
        match = re.search(rf"^enum {enum_name}\s*\{{([^}}]*)\}}", path.read_text(encoding="utf-8"), re.M)
        if match:
            body = re.sub(r"//[^\n]*", "", match.group(1))
            return [re.sub(r"\s*=.*", "", part).strip() for part in body.split(",") if part.strip()]
    raise SystemExit(f"No script of the suite defines enum {enum_name}.")


def component_attributes(chain, kind, defaults):
    """The attributes a component resolves to over a chain from prefab_chain, and the ID of its
    block in the chain's first root that has it. A block whose ID differs from the block of the
    prefab it inherits replaces that block, so its unset attributes fall back to the defaults."""
    resolved, block_id = dict(defaults), ""
    for root in reversed(chain):
        block = root.component(kind)
        if not block:
            continue
        if block_id and block.id != block_id:
            resolved = dict(defaults)
        block_id = block.id
        resolved.update(block.attributes)
    return resolved, block_id


def numbers(text):
    return [float(part) for part in text.split()]


def read_prefab(path):
    """Read prefab component IDs and attributes, including scalar arrays."""
    root = read_file(path)[0]
    components = {}
    container = root.child("components")
    for block in container.children if container else []:
        attributes = dict(block.attributes)
        for child in block.children:
            if child.lines:
                attributes[child.kind] = " ".join(child.lines)
        components[block.kind] = {"id": f'"{{{block.id}}}"' if block.id else "", "attributes": attributes}
    return (resource_path(root.ancestor) if root.ancestor else None), components


def read_chain(prefab):
    """The component blocks of a prefab merged over those of the suite prefabs it inherits and
    over INHERITED, the nearest prefab's value winning. A block under another ID than the one it
    inherits replaces that block, which the merge cannot follow, so the chain is refused."""
    chain = []
    while prefab:
        prefab, components = read_prefab(prefab)
        chain.append(components)
    merged = {name: {"id": "", "attributes": dict(values)} for name, values in INHERITED.items()}
    for components in reversed(chain):
        for name, block in components.items():
            entry = merged.setdefault(name, {"id": "", "attributes": {}})
            if block["id"] and entry["id"] and block["id"] != entry["id"]:
                raise SystemExit(f"{name} {block['id']} replaces the inherited block {entry['id']}; patch it under the inherited ID.")
            entry["id"] = block["id"] or entry["id"]
            entry["attributes"].update(block["attributes"])
    return merged


def chain_tune(chain):
    """The tune a read_chain chain carries, as numbers: Mass nan where no prefab authors one, the
    thrusts only where one does, and ThrustPoints as a list of points."""
    rigid, buoyancy = chain["RigidBody"]["attributes"], chain[BUOYANCY]["attributes"]
    tune = {"Mass": float(rigid.get("Mass", "nan")), "CenterOfMass": numbers(rigid["CenterOfMass"]),
            "LinearDamping": float(rigid["LinearDamping"])}
    for name in INHERITED[BUOYANCY]:
        value = numbers(buoyancy[name])
        tune[name] = value if len(value) == 3 else value[0]
    if not tune["UseBoundingBox"]:
        raise SystemExit("The native tuning model requires UseBoundingBox; a different lift-point layout must be measured separately.")
    for name in ("ThurstForward", "ThurstReverse", "ThurstSteering"):
        if name in buoyancy:
            tune[name] = float(buoyancy[name])
    points = numbers(buoyancy.get("ThrustPoints", ""))
    tune["ThrustPoints"] = [points[index:index + 3] for index in range(0, len(points) - 2, 3)]
    if RESERVE in chain:
        defaults = script_defaults(RESERVE)
        for name in RESERVE_FIELDS:
            tune[name] = float(chain[RESERVE]["attributes"].get(name, defaults[name]))
    return tune


def config_path(boat):
    found = [base / "tools/boats" / f"{boat}.json" for base in (SUITE, WORKSPACE / "ArmaAssets")
             if (base / "tools/boats" / f"{boat}.json").is_file()]
    if len(found) != 1:
        raise SystemExit(f"Expected one tools/boats/{boat}.json; found {len(found)}.")
    return found[0]


def load_config(boat):
    return json.loads(config_path(boat).read_text(encoding="utf-8"))


def trials_prefab(config):
    """Find the boat's trial prefab by its production ancestor and probe component."""
    boat = resource_path(config["prefab"])
    if not boat:
        raise SystemExit(f"The boat prefab {config['prefab']} is not in the suite.")
    relative = next(boat.parent.relative_to(addon) for addon in ADDONS if boat.is_relative_to(addon))
    found = []
    for path in sorted(path for addon in ADDONS for path in (addon / relative).glob("*.et")):
        root = read_file(path)[0]
        if resource_path(root.ancestor) == boat and root.component(PROBE):
            found.append(path)
    if len(found) != 1:
        raise SystemExit(f"Expected one trials prefab at {relative.as_posix()} in the suite that inherits {boat.name} and adds {PROBE}; found {len(found)}.")
    meta = found[0].with_name(found[0].name + ".meta")
    name = re.search(r'Name "(\{\w+\}[^"]+)"', meta.read_text(encoding="utf-8")) if meta.is_file() else None
    if not name:
        raise SystemExit(f"{found[0].name} has no .meta naming its GUID; a Workbench validate registers it.")
    return name.group(1), found[0]


def ancestry_block_ids(chain, kinds):
    """The block ID of each component class along a prefab chain. Every prefab in the chain must
    patch its ancestor's block under the same ID, or the entity would patch a replaced block."""
    ids = {}
    for kind in kinds:
        found = [root.component(kind).id for root in chain if root.component(kind)]
        if not found:
            raise SystemExit(f"No prefab in the trials prefab's ancestry within the suite has a {kind} block.")
        if len(set(found)) != 1:
            raise SystemExit(f"The trials prefab's ancestry replaces its {kind} block: IDs " + ", ".join(found) + ".")
        ids[kind] = found[0]
    return ids


def propulsor_positions(chain):
    """Inherited slot positions of actual outboard/pod components, not filename guesses."""
    slots = {}
    manager_id = ""
    for root in reversed(chain):
        manager = root.component("SlotManagerComponent")
        if manager:
            if manager_id and manager.id != manager_id:
                slots.clear()
            manager_id = manager.id
        container = manager.child("Slots") if manager else None
        for slot in container.children if container else []:
            slots.setdefault(slot.name, {}).update(slot.attributes)
    positions = {}
    for name, attributes in slots.items():
        prefab = resource_path(attributes.get("Prefab", ""))
        if prefab and any(root.component(kind) for root in prefab_chain(read_file(prefab)[0])
                          for kind in ("CBM_OutboardComponent", "CBM_PodComponent")):
            positions[name] = numbers(attributes.get("Offset", "0 0 0"))
    return positions


def outboard_slots(chain):
    """The slot names of inherited native thrust locations, including azimuth pods."""
    return list(propulsor_positions(chain))


def number(value, digits=6):
    text = f"{float(value):.{digits}f}".rstrip("0").rstrip(".")
    return "0" if text in ("", "-0") else text


def vector(values):
    return " ".join(number(value) for value in values)
