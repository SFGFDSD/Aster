#!/usr/bin/env python3
"""Generate a movable VirtualBox 7 configuration for a newly built VDI.
The default execution engine is intentional. Never force IEM on a user's PC.
No shared folders, host drives, host paths, USB or drag/drop. Text sharing off by default.
"""

from pathlib import Path
import argparse
import struct
import uuid
from xml.sax.saxutils import quoteattr

p = argparse.ArgumentParser()
p.add_argument("image", type=Path)
p.add_argument("config", type=Path)
a = p.parse_args()
if a.image.resolve().parent != a.config.resolve().parent:
    p.error("Put the .vdi and .vbox in the same directory")
if a.config.suffix != ".vbox" or a.image.suffix != ".vdi":
    p.error("Expected .vdi and .vbox")
with a.image.open("rb") as f:
    header = f.read(512)
if struct.unpack_from("<II", header, 64) != (0xBEDA107F, 0x00010001):
    p.error("Need VDI 1.1")
disk = uuid.UUID(bytes_le=header[392:408])
vm = uuid.uuid4()
mac = "080027" + vm.hex[-6:].upper()
# Keep the base VM distinct from earlier machines.
label = "Aster 0.12.0-dev.1" if a.config.stem == "Aster" else a.config.stem + " - " + vm.hex[:6]
xml = f'''<?xml version="1.0" encoding="UTF-8"?>
<VirtualBox xmlns="http://www.virtualbox.org/" version="1.19-linux">
  <Machine uuid="{{{vm}}}" name={quoteattr(label)} OSType="Other_64" snapshotFolder="Snapshots">
    <Description>Aster 0.12.0-dev.1 • x86-64 • legacy BIOS / PIIX4 IDE / 82540EM / AC97</Description>
    <MediaRegistry>
      <HardDisks>
        <HardDisk uuid="{{{disk}}}" location={quoteattr(a.image.name)} format="VDI" type="Normal"/>
      </HardDisks>
    </MediaRegistry>
    <ExtraData>
      <ExtraDataItem name="CustomVideoMode1" value="1280x800x32"/>
    </ExtraData>
    <Hardware>
      <CPU count="1">
        <PAE enabled="true"/>
        <LongMode enabled="true"/>
      </CPU>
      <Memory RAMSize="2048"/>
      <Boot>
        <Order position="1" device="HardDisk"/>
        <Order position="2" device="None"/>
        <Order position="3" device="None"/>
        <Order position="4" device="None"/>
      </Boot>
      <Display controller="VBoxVGA" VRAMSize="64" accelerate3D="false"/>
      <BIOS><IOAPIC enabled="true"/></BIOS>
      <Network>
        <Adapter slot="0" enabled="true" MACAddress="{mac}" type="82540EM" cable="true">
          <NAT localhost-reachable="false"/>
        </Adapter>
      </Network>
      <UART><Port slot="0" enabled="true" IOBase="0x3f8" IRQ="4" hostMode="Disconnected"/></UART>
      <AudioAdapter controller="AC97" codec="STAC9700" driver="Default" enabled="true" enabledIn="false" enabledOut="true"/>
      <Clipboard mode="Disabled"/>
      <RTC localOrUTC="UTC"/>
      <StorageControllers>
        <StorageController name="IDE" type="PIIX4" PortCount="2" useHostIOCache="true" Bootable="true">
          <AttachedDevice type="HardDisk" hotpluggable="false" port="0" device="0">
            <Image uuid="{{{disk}}}"/>
          </AttachedDevice>
        </StorageController>
      </StorageControllers>
    </Hardware>
  </Machine>
</VirtualBox>
'''
with a.config.open("x", encoding="utf-8") as f:
    f.write(xml)
print("Created", a.config, "VDI UUID", disk)
