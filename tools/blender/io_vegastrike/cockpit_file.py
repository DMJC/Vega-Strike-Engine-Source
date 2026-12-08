# SPDX-License-Identifier: GPL-3.0-or-later
# Vega Strike Blender tools: cockpit definition files (.cpt).
#
# Pure Python (no bpy). A .cpt is XML: a <Cockpit> root whose attributes name
# the 2D art, the 3D mesh (mesh="...") and offsets, holding one element per HUD
# item (<VDU>, <ShieldF>, <Crosshairs>, ...). An element with texture="X.png" is
# drawn on that texture of the cockpit mesh; its xcent/ycent/width/height are
# then positions in the texture, -1..1 with y up.
#
# Elements and attributes the add-on does not edit are kept as they were,
# comments included.

import xml.etree.ElementTree as ET
from typing import Dict, List, Optional

# Element names the engine accepts (engine/src/gfx/cockpit_xml.cpp), by kind
VDU_TAGS = ["VDU", "LeftVDU", "RightVDU"]
GAUGE_TAGS = [
    "ShieldF", "ShieldB", "ShieldL", "ShieldR",
    "ArmorF", "ArmorB", "ArmorL", "ArmorR",
    "Fuel", "Energy", "WarpEnergy", "Hull", "Eject", "Lock", "MissileLock", "Jump", "ECM",
    "Speed", "SetSpeed", "Auto", "Collision", "FPS", "WarpFieldStrength", "MASSEFFECT",
    "MAUTO", "MSPEC", "MFLIGHTCOMP", "MTURRET", "MECM", "MCLOAK", "MTRAVEL",
    "MRECFIRE", "MRECMISSILE", "MRECMLOCK", "MRECTLOCK", "MCOLLISIONWARNING", "MJUMP", "MDOCK",
    "TargetShieldF", "TargetShieldB", "TargetShieldR", "TargetShieldL",
    "ShieldFRT", "ShieldBRT", "ShieldFLT", "ShieldBLT", "ShieldFRB", "ShieldBRB", "ShieldFLB", "ShieldBLB",
    "ArmorFRT", "ArmorBRT", "ArmorFLT", "ArmorBLT", "ArmorFRB", "ArmorBRB", "ArmorFLB", "ArmorBLB",
]
OTHER_TAGS = ["Radar", "RearRadar", "Panel", "Crosshairs"]
ELEMENT_TAGS = VDU_TAGS + GAUGE_TAGS + OTHER_TAGS
# Elements that can go on the mesh (the reticle always stays on the screen)
DISPLAYABLE_TAGS = [t for t in ELEMENT_TAGS if t != "Crosshairs"]

PLACEMENT = ("xcent", "ycent", "width", "height")


class Element:
    def __init__(self, node: ET.Element):
        self.node = node

    @property
    def tag(self) -> str:
        return self.node.tag

    def get(self, name, default=None):
        return self.node.get(name, default)

    def set(self, name, value):
        if value is None or value == "":
            self.node.attrib.pop(name, None)
        else:
            self.node.set(name, value if isinstance(value, str) else _num(value))

    @property
    def texture(self) -> str:
        return self.node.get("texture", "")

    def placement(self):
        """(xcent, ycent, width, height), None where not given"""
        out = []
        for name in PLACEMENT:
            try:
                out.append(float(self.node.get(name)))
            except (TypeError, ValueError):
                out.append(None)
        return tuple(out)


def _num(v: float) -> str:
    text = "%.4f" % v
    text = text.rstrip("0").rstrip(".")
    return text if text not in ("-0", "") else "0"


class CockpitFile:
    def __init__(self, path: Optional[str] = None):
        if path:
            parser = ET.XMLParser(target=ET.TreeBuilder(insert_comments=True))
            self.tree = ET.parse(path, parser)
            self.root = self.tree.getroot()
            if self.root.tag != "Cockpit":
                raise ValueError("%s is not a cockpit file (no <Cockpit>)" % path)
        else:
            self.root = ET.Element("Cockpit")
            self.root.text = "\n"
            self.tree = ET.ElementTree(self.root)

    @property
    def attributes(self) -> Dict[str, str]:
        return self.root.attrib

    @property
    def mesh(self) -> str:
        return self.root.get("mesh", "")

    @mesh.setter
    def mesh(self, value):
        if value:
            self.root.set("mesh", value)
        else:
            self.root.attrib.pop("mesh", None)

    def elements(self) -> List[Element]:
        return [Element(n) for n in self.root if isinstance(n.tag, str)]

    def add(self, tag: str, **attributes) -> Element:
        node = ET.SubElement(self.root, tag)
        node.tail = "\n"
        for k, v in attributes.items():
            if v is not None:
                node.set(k, v if isinstance(v, str) else _num(v))
        return Element(node)

    def remove(self, element: Element):
        self.root.remove(element.node)

    def save(self, path):
        text = ET.tostring(self.root, encoding="unicode")
        text = text.replace(" />", "/>")      # as the cockpit files are written by hand
        with open(path, "w", encoding="utf-8") as f:
            f.write(text + ("\n" if not text.endswith("\n") else ""))
