"""Find the playback node on the USB hub built into the Reverb."""
import json
from pathlib import Path
import subprocess
import sys

cards = set()
for card in Path("/sys/class/sound").glob("card[0-9]*"):
    device = (card / "device").resolve()
    for parent in device.parents:
        product = parent / "product"
        if product.is_file() and product.read_text().strip() == "HP Windows Mixed Reality":
            cards.add(card.name[4:])
            break

for node in json.loads(subprocess.check_output(["pw-dump"])):
    props = (node.get("info") or {}).get("props", {})
    if props.get("media.class") == "Audio/Sink" and str(props.get("alsa.card")) in cards:
        print(props["object.serial"])
        break
else:
    sys.exit("Reverb speaker output unavailable, continuing silently.")
