"""Stage player-visible Nexia branding while keeping the upstream package identity."""

from pathlib import Path
import sys
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[2]
APPX = "http://schemas.microsoft.com/appx/manifest/foundation/windows10"
UAP = "http://schemas.microsoft.com/appx/manifest/uap/windows10"
VCLIBS = {"Name": "Microsoft.VCLibs.140.00", "MinVersion": "14.0.0.0",
          "Publisher": "CN=Microsoft Corporation, O=Microsoft Corporation, L=Redmond, S=Washington, C=US"}
PHONE = "http://schemas.microsoft.com/appx/2014/phone/manifest"


def web_page(source):
    # Keep the original page usable directly by the stock build and local web tests.
    page = source.read_bytes()
    for original, replacement in (
        (b'data-brand="greenhouse"', b'data-brand="nexia"'),
        (b'<title>Greenhouse on your console</title>', b'<title>Nexia PC on your console</title>'),
        (b'>G</span> Greenhouse</div>', b'>N</span> Nexia PC</div>'),
    ):
        if page.count(original) != 1:
            raise ValueError("unexpected brand markup in console.html")
        page = page.replace(original, replacement)
    return page


def stage_brand(stage):
    # ElementTree may rewrite prefix names unless they are registered explicitly.
    # The root's IgnorableNamespaces attribute refers to the names through text.
    for prefix, uri in (("", APPX), ("uap", UAP), ("mp", PHONE)):
        ET.register_namespace(prefix, uri)
    path = stage / "AppxManifest.xml"
    manifest = ET.parse(path)
    dependencies = manifest.find(f"{{{APPX}}}Dependencies")
    if dependencies.find(f"{{{APPX}}}PackageDependency") is None:
        ET.SubElement(dependencies, f"{{{APPX}}}PackageDependency", VCLIBS)
    properties = manifest.find(f"{{{APPX}}}Properties")
    properties.find(f"{{{APPX}}}DisplayName").text = "Nexia PC"
    properties.find(f"{{{APPX}}}PublisherDisplayName").text = "Nexia PC"
    tile = manifest.find(f".//{{{UAP}}}VisualElements")
    tile.set("DisplayName", "Nexia PC")
    tile.set("Description", "Play your PC games on Xbox in Developer Mode")
    tile.set("BackgroundColor", "#071421")
    manifest.write(path, encoding="utf-8", xml_declaration=True)
    (stage / "guest/web/console.html").write_bytes(web_page(ROOT / "corpus/web/console.html"))


if __name__ == "__main__":
    stage_brand(Path(sys.argv[1]))
