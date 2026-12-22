"""Generate an original-style Speedrun shortcut from the player's own menu.

No game changes: output is a new candidate asset for a reviewed loader.
The time-attack dispatch is an existing registered game action, not a new
engine hook or an independent campaign mode.
"""
import argparse
import hashlib
from pathlib import Path
import re
from menu_readiness import MENU
from baseline_snapshot import linked

MENU_PATH = "Supreme/Main_Menu/Main_Menu/ID_MAIN_MENU.txt"
BASE_SHA256 = MENU[MENU_PATH]
# This is authored markup using the publicly mapped original grammar.
SPEEDRUN_ID = b"ID_ARCADE_TIME_ATTACK_SEQUENCE"
BLOCK = (
    b'Menu_Button {\r\nMenu_Button {\r\n'
    b'name\t= "ID_ARCADE_TIME_ATTACK_SEQUENCE";\r\n'
    b'location\t= {368,264,0};\r\n'
    b'label\t= "Speedrun";\r\n};\r\nSr_Mesh_Plane_Render {\r\n'
    b'name\t= "Item_Button";\r\n};\r\n};\r\n'
)
EXPECTED_IDS = (
    b"ID_ARCADE_MENU", b"ID_CHAMPIONSHIP_SEQUENCE", b"ID_PRACTISE_MENU_SEQUENCE",
    b"ID_MULTIPLAYER_MENU", b"ID_OPTIONS_MENU", b"ID_EXIT_FROM_MAIN_MENU",
    b"ID_OEE_SEQUENCE", b"ID_HALL_OF_FAME_SEQUENCE",
)
BUTTON = re.compile(rb'Menu_Button \{\r\nMenu_Button \{\r\nname\t= "([^"]+)";\r\n'
                    rb'location\t= \{([0-9.]+),([0-9.]+),0\};\r\n')


def _number(value):
    return f"{value:.2f}".rstrip("0").rstrip(".").encode("ascii")


def build_menu(original, require_reference=True):
    if len(original)>65536 or (require_reference and hashlib.sha256(original).hexdigest()!=BASE_SHA256):
        raise ValueError("Unsupported main menu variant; preserve it unchanged.")
    matches=list(BUTTON.finditer(original))
    if tuple(m.group(1) for m in matches)!=EXPECTED_IDS or SPEEDRUN_ID in original:
        raise ValueError("Unexpected menu buttons; no patch generated.")
    # Keep Arcade in the original slot, insert Speedrun just below it and
    # shift all lower native buttons as a group. Original action IDs and text
    # stay byte-identical; only the position fields move.
    def shift(match):
        if match.group(1)==b"ID_ARCADE_MENU":
            return match.group(0)
        return re.sub(rb'\{[0-9.]+,[0-9.]+,0\}',b'{'+_number(float(match.group(2))+8)+
                      b','+_number(float(match.group(3))+48)+b',0}',match.group(0),count=1)
    result=BUTTON.sub(shift,original)
    marker=b'Menu_Button {\r\nMenu_Button {\r\nname\t= "ID_CHAMPIONSHIP_SEQUENCE";'
    if result.count(marker)!=1:raise ValueError("Missing Speedrun position.")
    result=result.replace(marker,BLOCK+marker,1)
    return result


def generate(game_root,destination):
    root=Path(game_root).absolute()
    for part in (root,*root.parents):
        if linked(part):raise ValueError("Use a non-redirected game root.")
    source=root
    for part in MENU_PATH.split("/"):
        source/=part
        if linked(source):raise ValueError("Menu path contains a redirect.")
    with source.open("rb") as f:raw=f.read(65537)
    result=build_menu(raw)
    destination=Path(destination).absolute()
    # Separate output only; no overwrite of any prior asset or game file.
    if destination.is_relative_to(root):raise ValueError("Choose an output outside the original game.")
    for part in (destination.parent,*destination.parent.parents):
        if linked(part):raise ValueError("Candidate destination is redirected.")
    with destination.open("xb") as f:f.write(result)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game_root",type=Path)
    parser.add_argument("output",type=Path)
    args=parser.parse_args()
    try:generate(args.game_root,args.output)
    except (OSError,ValueError) as exc:parser.exit(2,f"SSC: {exc}\n")
    print("Candidate generated; native runtime not verified.")
