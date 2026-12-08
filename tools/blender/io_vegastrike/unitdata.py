# SPDX-License-Identifier: GPL-3.0-or-later
# Vega Strike Blender tools: a ship's entry in units.json.
#
# Pure Python (no bpy). Reads and writes the fields the add-on edits, in the
# formats the engine parses (libraries/cmd/unit_csv.cpp):
#
#   Mesh    {file;random start frame;random start seconds}...
#   Mounts  {weapon;ammo;volume;size;x;y;z;xyscale;zscale;Rx;Ry;Rz;Qx;Qy;Qz;function;maxfunction[;banked]}...
#   Dock    {type;x;y;z;radius;minradius}...
#   Light   {file;x;y;z;scale;r;g;b;a;activation;Rx;Ry;Rz;Qx;Qy;Qz}...
#
# R is the forward direction and Q the up direction, in the engine's axes, in
# the mesh file's units (the engine multiplies everything by Unit_Scale).
#
# Saving rewrites only the edited fields of the one entry, as text, so the rest
# of units.json (formatting, order, other units) is left exactly as it was.

import json
import re
from dataclasses import dataclass, field
from typing import List, Optional, Tuple

Vec = Tuple[float, float, float]


def _elements(text: str) -> List[List[str]]:
    """'{a;b}{c;d}' -> [['a', 'b'], ['c', 'd']]"""
    return [part.split(";") for part in re.findall(r"\{([^}]*)\}", text or "")]


def _f(fields, i, default=0.0):
    try:
        v = fields[i].strip()
        return float(v) if v else default
    except (IndexError, ValueError):
        return default


def _i(fields, i, default=0):
    try:
        v = fields[i].strip()
        return int(float(v)) if v else default
    except (IndexError, ValueError):
        return default


def _s(fields, i, default=""):
    try:
        return fields[i].strip()
    except IndexError:
        return default


def _num(v: float) -> str:
    """The shortest text that reads back as exactly the same number: 0, 1, 2.5, -0.305"""
    if v == 0:
        return "0"
    text = repr(float(v))
    return text[:-2] if text.endswith(".0") else text


@dataclass
class MeshRef:
    file: str
    start_frame: str = ""
    start_seconds: str = ""


@dataclass
class Mount:
    weapon: str = ""
    ammo: int = -1
    volume: int = 0
    size: str = "Light Medium Heavy Special"
    position: Vec = (0.0, 0.0, 0.0)
    xyscale: float = 0.0
    zscale: float = 0.0
    forward: Vec = (0.0, 0.0, 1.0)
    up: Vec = (0.0, 1.0, 0.0)
    function: float = 1.0
    max_function: float = 1.0
    banked: Optional[bool] = None


@dataclass
class Dock:
    type: int = 0                   # 0 outside, 1 inside, 10/11 connected outside/inside
    position: Vec = (0.0, 0.0, 0.0)
    radius: float = 1.0
    min_radius: float = 0.0


@dataclass
class Light:
    file: str = "supernova.png.bfxm"
    position: Vec = (0.0, 0.0, 0.0)
    scale: float = 1.0
    color: Tuple[float, float, float, float] = (1.0, 1.0, 1.0, 1.0)
    activation: Optional[float] = None      # speed at which an engine glow lights; None = the game's default
    forward: Vec = (0.0, 0.0, 1.0)
    up: Vec = (0.0, 1.0, 0.0)


# ---------------------------------------------------------------- parsing

def parse_meshes(text) -> List[MeshRef]:
    return [MeshRef(_s(f, 0), _s(f, 1), _s(f, 2)) for f in _elements(text) if _s(f, 0)]


def parse_mounts(text) -> List[Mount]:
    out = []
    for f in _elements(text):
        m = Mount()
        m.weapon = _s(f, 0)
        m.ammo = _i(f, 1, -1)
        m.volume = _i(f, 2, 0)
        m.size = _s(f, 3)
        m.position = (_f(f, 4), _f(f, 5), _f(f, 6))
        m.xyscale = _f(f, 7)
        m.zscale = _f(f, 8)
        m.forward = (_f(f, 9), _f(f, 10), _f(f, 11, 1.0))
        m.up = (_f(f, 12), _f(f, 13, 1.0), _f(f, 14))
        m.function = _f(f, 15, 1.0)
        m.max_function = _f(f, 16, 1.0)
        banked = _s(f, 17)
        m.banked = None if banked == "" else banked.lower() in ("1", "true", "yes")
        out.append(m)
    return out


def parse_docks(text) -> List[Dock]:
    return [Dock(_i(f, 0), (_f(f, 1), _f(f, 2), _f(f, 3)), _f(f, 4), _f(f, 5)) for f in _elements(text)]


def parse_lights(text) -> List[Light]:
    out = []
    for f in _elements(text):
        light = Light()
        light.file = _s(f, 0)
        light.position = (_f(f, 1), _f(f, 2), _f(f, 3))
        light.scale = _f(f, 4, 1.0)
        light.color = (_f(f, 5, 1.0), _f(f, 6, 1.0), _f(f, 7, 1.0), _f(f, 8, 1.0))
        act = _s(f, 9)
        light.activation = float(act) if act else None
        light.forward = (_f(f, 10), _f(f, 11), _f(f, 12, 1.0))
        light.up = (_f(f, 13), _f(f, 14, 1.0), _f(f, 15))
        out.append(light)
    return out


# ---------------------------------------------------------------- formatting

def _vec(v: Vec) -> List[str]:
    return [_num(c) for c in v]


def format_meshes(meshes: List[MeshRef]) -> str:
    return "".join("{%s;%s;%s}" % (m.file, m.start_frame, m.start_seconds) for m in meshes)


def format_mounts(mounts: List[Mount]) -> str:
    parts = []
    for m in mounts:
        fields = [m.weapon, str(m.ammo), str(m.volume), m.size, *_vec(m.position),
                  _num(m.xyscale) if m.xyscale else "", _num(m.zscale) if m.zscale else "",
                  *_vec(m.forward), *_vec(m.up), _num(m.function), _num(m.max_function)]
        if m.banked is not None:
            fields.append("true" if m.banked else "false")
        parts.append("{" + ";".join(fields) + "}")
    return "".join(parts)


def format_docks(docks: List[Dock]) -> str:
    return "".join("{%d;%s;%s;%s}" % (d.type, ";".join(_vec(d.position)), _num(d.radius), _num(d.min_radius))
                   for d in docks)


def format_lights(lights: List[Light]) -> str:
    parts = []
    for light in lights:
        fields = [light.file, *_vec(light.position), _num(light.scale), *[_num(c) for c in light.color],
                  "" if light.activation is None else _num(light.activation),
                  *_vec(light.forward), *_vec(light.up)]
        parts.append("{" + ";".join(fields) + "}")
    return "".join(parts)


# ---------------------------------------------------------------- units.json

class UnitsFile:
    """units.json, for reading one unit and saving changes to a few of its fields."""

    def __init__(self, path):
        self.path = path
        with open(path, encoding="utf-8") as f:
            self.text = f.read()
        self.units = json.loads(self.text)

    def keys(self):
        return [u.get("Key", "") for u in self.units]

    def get(self, key) -> Optional[dict]:
        for u in self.units:
            if u.get("Key") == key:
                return u
        return None

    def _entry_span(self, key) -> Tuple[int, int]:
        """Where the unit's {...} object is in the file text."""
        match = re.search(r'"Key"\s*:\s*%s\s*,' % re.escape(json.dumps(key)), self.text)
        if not match:
            raise KeyError(key)
        start = self.text.rfind("{", 0, match.start())
        depth, i, in_string = 0, start, False
        while i < len(self.text):
            c = self.text[i]
            if in_string:
                if c == "\\":
                    i += 1
                elif c == '"':
                    in_string = False
            elif c == '"':
                in_string = True
            elif c == "{":
                depth += 1
            elif c == "}":
                depth -= 1
                if depth == 0:
                    return start, i + 1
            i += 1
        raise ValueError("unterminated entry for %s" % key)

    def set_fields(self, key, values: dict):
        """Sets string fields of one unit, changing only those values in the text.
        Fields the entry lacks are added after "Key"."""
        start, end = self._entry_span(key)
        entry = self.text[start:end]
        for name, value in values.items():
            encoded = json.dumps(value, ensure_ascii=False)
            pattern = re.compile(r'("%s"\s*:\s*)"(?:[^"\\]|\\.)*"' % re.escape(name))
            if pattern.search(entry):
                entry = pattern.sub(lambda m: m.group(1) + encoded, entry, count=1)
            else:
                key_match = re.search(r'("Key"\s*:\s*"(?:[^"\\]|\\.)*",)(\s*)', entry)
                indent = key_match.group(2)
                entry = (entry[:key_match.end(1)] + indent + '"%s": %s,' % (name, encoded)
                         + entry[key_match.end(1):])
        new_text = self.text[:start] + entry + self.text[end:]
        json.loads(new_text)            # never write a broken file
        self.text = new_text
        self.units = json.loads(new_text)
        for name, value in values.items():
            self.get(key)[name] = value

    def save(self):
        with open(self.path, "w", encoding="utf-8") as f:
            f.write(self.text)
