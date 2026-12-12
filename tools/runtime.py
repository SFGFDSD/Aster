"""Assemble the binary *application* runtime, not a distro or a host rootfs.
Use with the Debian trixie toolchain. No shell, init, driver or OS kernel bundled.
"""

import pathlib, os, sys, re, subprocess, shutil, ssl

Path = pathlib.Path
w = Path(sys.argv[1])
root = w / "root"
arch = "x86_64-linux-gnu"
lib = Path(os.getenv("L", f"/usr/lib/{arch}"))
prefix = lib.parents[1]
usr = lib.parent.parent
soft = w / f"soft/usr/lib/{arch}"
if not (soft / "libEGL.so.1").exists():
    raise SystemExit("Build Mesa softpipe before runtime staging")
os.environ["LD_LIBRARY_PATH"] = os.pathsep.join(
    filter(None, [str(soft), os.getenv("LD_LIBRARY_PATH")])
)
# Keep the license notices for third-party runtime objects.
manifest = {}


def copy(name, source):
    p = root / name.lstrip("/")
    f = Path(source)
    p.parent.mkdir(parents=True, exist_ok=True)
    if p.exists():
        p.unlink()
    shutil.copy2(f, p, follow_symlinks=True)
    manifest[name] = str(f.resolve())


def text(name, txt):
    p = root / name.lstrip("/")
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_text(txt)


def binary(name, source):
    copy(name, source)
    out = subprocess.check_output(["ldd", source], text=True)
    for line in out.splitlines():
        if "not found" in line:
            raise RuntimeError(str(source) + " " + line)
        m = re.match(r"\s*(\S+) => (/\S+) \(", line)
        if not m:
            continue
        soname, path = m.groups()
        dest = f"/lib/{arch}/{soname}"
        if dest not in manifest:
            copy(dest, path)


plugins = """coreelements typefindfunctions playback autodetect videoconvertscale videorate videocrop videofilter deinterlace videobox audioconvert audioresample audiorate audiomixer audiofx volume app pbtypes rawparse isomp4 matroska id3demux audioparsers wavparse videoparsersbad gio soup subenc subparse opus vorbis ogg faad openh264 vpx jpeg png""".split()

for name in plugins:
    so = f"libgst{name}.so"
    binary("/system/gst/" + so, lib / "gstreamer-1.0" / so)
binary("/system/gst/libgstastersink.so", w / "libgstastersink.so")
for f in [
    "WebKitNetworkProcess",
    "WebKitWebProcess",
    "WebKitGPUProcess",
    "injected-bundle/libwebkit2gtkinjectedbundle.so",
]:
    name = "webkit2gtk-4.1/" + f
    if (lib / name).exists():
        binary(f"/usr/lib/{arch}/" + name, lib / name)
binary(
    f"/lib/{arch}/gstreamer1.0/gstreamer-1.0/gst-plugin-scanner",
    lib / "gstreamer1.0/gstreamer-1.0/gst-plugin-scanner",
)

for so in ("libGLESv2.so.2", "libEGL.so.1", "libglapi.so.0"):
    binary(f"/lib/{arch}/" + so, soft / so)
binary(f"/usr/lib/{arch}/dri/swrast_dri.so", soft / "dri/swrast_dri.so")
binary("/system/aster", w / "aster")
copy("/lib64/ld-linux-x86-64.so.2", "/lib64/ld-linux-x86-64.so.2")
for name in [
    "libnss_dns.so.2",
    "libnss_files.so.2",
    "libresolv.so.2",
    "libnss_compat.so.2",
    "libgcc_s.so.1",
    "libdl.so.2",
]:
    copy(f"/lib/{arch}/" + name, f"/lib/{arch}/" + name)
binary(f"/usr/lib/{arch}/gio/modules/libgiognutls.so", lib / "gio/modules/libgiognutls.so")
copy("/usr/share/glib-2.0/schemas/gschemas.compiled", usr / "share/glib-2.0/schemas/gschemas.compiled")
for f in Path("/usr/lib/locale/C.utf8").rglob("*"):
    if f.is_file():
        copy(str(f), f)
for f in [
    "dejavu/DejaVuSans.ttf",
    "dejavu/DejaVuSans-Bold.ttf",
    "dejavu/DejaVuSansMono.ttf",
    "wqy/wqy-zenhei.ttc",
]:
    copy("/system/fonts/" + f.split("/")[-1], "/usr/share/fonts/truetype/" + f)
# Ship only the Debian Mozilla bundle, never local/enterprise/sandbox roots.
# Respect individual CA exclusions in the Debian package configuration.
mozz = Path("/usr/share/ca-certificates/mozilla")
excluded = {
    Path(i[1:]).name
    for i in Path("/etc/ca-certificates.conf").read_text().splitlines()
    if i.startswith("!mozilla/")
}
certs = sorted(p for p in mozz.glob("*.crt") if p.name not in excluded)
if len(certs) < 80:
    raise SystemExit("Missing ca-certificates Mozilla bundle")
stock = "".join(p.read_text().strip() + "\n" for p in certs)
if "PRIVATE KEY" in stock:
    raise SystemExit("Invalid CA source")
ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
ctx.load_verify_locations(cadata=stock)
print("Mozilla roots:", ctx.cert_store_stats()["x509_ca"])
text("/etc/ssl/certs/ca-certificates.crt", stock)
manifest["/etc/ssl/certs/ca-certificates.crt"] = "ca-certificates:mozilla"
text(
    "/etc/fonts/fonts.conf",
    """<?xml version="1.0"?>
<!DOCTYPE fontconfig SYSTEM "urn:fontconfig:fonts.dtd">
<fontconfig><dir>/system/fonts</dir><cachedir>/var/cache/fontconfig</cachedir>
<alias><family>sans-serif</family><prefer><family>DejaVu Sans</family><family>WenQuanYi Zen Hei</family></prefer></alias>
<alias><family>monospace</family><prefer><family>DejaVu Sans Mono</family><family>WenQuanYi Zen Hei</family></prefer></alias>
<alias><family>serif</family><prefer><family>DejaVu Sans</family><family>WenQuanYi Zen Hei</family></prefer></alias>
<match target="pattern"><test name="family" compare="eq"><string>Arial</string></test><edit name="family" mode="prepend" binding="strong"><string>DejaVu Sans</string></edit></match>
</fontconfig>""",
)
text("/etc/hosts", "127.0.0.1 localhost aster\n")
text("/etc/nsswitch.conf", "hosts: files dns\npasswd: files\ngroup: files\n")
text("/etc/passwd", "aster:x:1000:1000:Aster:/home/aster:/system/aster\n")
text("/etc/group", "aster:x:1000:\n")
text("/etc/services", "http 80/tcp\nhttps 443/tcp\ndomain 53/udp\n")
text("/etc/protocols", "ip 0 IP\ntcp 6 TCP\nudp 17 UDP\n")
text("/etc/hostname", "aster\n")
copy("/etc/localtime", "/usr/share/zoneinfo/Asia/Shanghai")
copy("/usr/share/zoneinfo/Asia/Shanghai", "/usr/share/zoneinfo/Asia/Shanghai")
for name in ("Orbit.mp4", "Tide.png", "Ridge.png"):
    copy("/system/media/" + name, w / "media" / name)
for name in ["start.html", "board.html", "media.html"]:
    copy("/system/" + name, Path(__file__).resolve().parents[1] / "apps" / name)
for name in ("globs", "globs2", "magic", "mime.cache"):
    copy("/usr/share/mime/" + name, "/usr/share/mime/" + name)
notice = w / "third-party.txt"
if notice.exists():
    copy("/system/ThirdParty.txt", notice)
(w / "runtime.tsv").write_text("".join(f"{k}\t{v}\n" for k, v in manifest.items()))
