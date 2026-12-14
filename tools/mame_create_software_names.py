#!/usr/bin/env python3
#  SPDX-License-Identifier: MIT
#
#  games247
#  mame_create_software_names.py
#
#  Creates resources/MAME/mamesoftware.xml, the full names of the sets in MAME's software lists
#  for the systems below, so a game in a MAME set (such as magicmus.zip) is listed by its name
#  (Magic Mushrooms). Run it with the folder holding MAME's hash files (the hash folder of the
#  MAME source or of a MAME install):
#
#  python3 tools/mame_create_software_names.py path/to/mame/hash
#
#  When a short name is in more than one list, the first list wins.
#

import os
import sys
import xml.etree.ElementTree as ElementTree
from xml.sax.saxutils import escape

# games247 system: MAME software lists, in order of preference.
SYSTEMS = {
    "bbcmicro": ["bbcb_flop_orig", "bbcb_flop", "bbcb_flop_us", "bbc_flop_hybrid", "bbcm_flop",
                 "bbcmc_flop", "bbc_cass", "bbc_rom", "bbcm_cart"],
    "electron": ["electron_flop", "electron_cass", "electron_cart", "electron_rom"],
}


def main():
    if len(sys.argv) != 2:
        sys.exit("usage: mame_create_software_names.py <MAME hash folder>")
    hash_dir = sys.argv[1]
    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
    out_path = os.path.join(root, "resources", "MAME", "mamesoftware.xml")

    lines = ["<!-- Generated from MAME's software lists by tools/mame_create_software_names.py -->",
             "<mamesoftware>"]
    for system, lists in SYSTEMS.items():
        names = {}
        for list_name in lists:
            path = os.path.join(hash_dir, list_name + ".xml")
            if not os.path.isfile(path):
                print("missing " + path)
                continue
            for software in ElementTree.parse(path).getroot().iter("software"):
                name = software.get("name")
                description = software.findtext("description", "").strip()
                if name and description and name not in names:
                    names[name] = description
        lines.append('\t<system name="%s">' % system)
        for name in sorted(names):
            lines.append('\t\t<game name="%s">%s</game>' %
                         (escape(name, {'"': "&quot;"}), escape(names[name])))
        lines.append("\t</system>")
        print("%s: %d names" % (system, len(names)))
    lines.append("</mamesoftware>")
    with open(out_path, "w", encoding="utf-8") as out:
        out.write("\n".join(lines) + "\n")


if __name__ == "__main__":
    main()
