#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""A restricted data converter, not AdGuard's SafariConverterLib or its JS engine.
No extension code, remote scriptlets, CSS declarations or HTML edits. The two
outputs are independent so exceptions never unblock the other rule category.
"""

import collections
import hashlib
import json
import lzma
from pathlib import Path
import re
import sys

SOURCE = Path(__file__).resolve().parents[1] / "third-party/filter-source"
LISTS = {
    "2_optimized": "149a821f41b2914a220baf51f29a89d61b3e4c99d09f0404be30504facdb236f",
    "224": "92892b68f10534cbb911a0b1031dfc3c6f49da5624a40441bec78cf80d1d57ef",
}
# All blocking is limited to subresources. Never block top-level visits.
TYPES = {
    "image": "image",
    "script": "script",
    "stylesheet": "style-sheet",
    "font": "font",
    "media": "media",
    "subdocument": "child-document",
    "xmlhttprequest": "fetch",
    "websocket": "websocket",
    "ping": "ping",
}
HOST = re.compile(r"(?:[a-z0-9][a-z0-9-]{0,62}\.)+[a-z0-9][a-z0-9-]{0,62}")
COSMETIC = re.compile(r"#@?[?$%]*#")


def inputs():
    for name, sha in LISTS.items():
        raw = lzma.decompress((SOURCE / (name + ".txt.xz")).read_bytes())
        if hashlib.sha256(raw).hexdigest() != sha:
            raise ValueError("unexpected rule input: " + name)
        for line in raw.decode("utf-8").splitlines():
            if line and not line.startswith(("!", "[")):
                yield name, line


def domains(source):
    items = source.lower().split(",") if source else []
    if any(not HOST.fullmatch(d.removeprefix("~")) for d in items):
        raise ValueError("domain syntax")
    positive = {"*" + d for d in items if not d.startswith("~")}
    negative = {"*" + d[1:] for d in items if d.startswith("~")}
    if positive and negative:
        raise ValueError("mixed scope")
    return positive, negative


def scope(positive, negative):
    if positive:
        return {"if-domain": sorted(positive)}
    if negative:
        return {"unless-domain": sorted(negative)}
    return {}


def action(trigger, kind, **kw):
    return {"trigger": trigger, "action": {"type": kind, **kw}}


def split(s):
    body, _, extra = s.partition("$")
    return body, extra.split(",") if extra else []


def translate(pattern):
    """Translate only anchored domains and bounded literal path/glob patterns."""
    if not pattern.isascii() or len(pattern) > 180 or re.search(r"[\s\\\[\]{}]", pattern):
        raise ValueError("special pattern")
    if pattern.startswith("||"):
        host, sep, path = pattern[2:].partition("/")
        if not sep:
            if not host.endswith("^"):
                raise ValueError("incomplete hostname")
            host = host[:-1]
        if not HOST.fullmatch(host.lower()):
            raise ValueError("wildcard host")
        # Enforce both hostname boundaries and exclude userinfo and path text.
        prefix = r"^https?://([^/@:]+\.)?" + host.replace(".", r"\.")
        if not sep:
            return [prefix + "[:/]"]
        tail = "/" + path
    elif pattern.startswith("/") and not (pattern.endswith("/") and pattern.count("/") == 2):
        prefix, tail = "", pattern
        if len(tail.strip("*|^/")) < 5:
            raise ValueError("broad path")
    else:
        raise ValueError("nonliteral/regex")
    if tail.endswith("^|"):
        raise ValueError("delimiter plus anchor")
    end = tail[-1:] in ("^", "|")
    path = tail[:-1] if end else tail
    if "|" in path or "^" in path or path.count("*") > 2 or "**" in path:
        raise ValueError("complex glob")
    quoted = re.sub(r"([.()+?])", r"\\\1", path).replace("*", ".*")
    result = prefix + quoted
    if tail.endswith("^"):
        return [result + "[^a-zA-Z0-9_.%-]", result + "$"]
    return [result + ("$" if end else "")]


def network(s):
    allow = s.startswith("@@")
    body, opts = split(s.removeprefix("@@"))
    tr, types = {}, set()
    for option in opts:
        if option in TYPES:
            types.add(TYPES[option])
        elif option in ("third-party", "~third-party"):
            tr["load-type"] = ["third-party" if option == "third-party" else "first-party"]
        elif option.startswith("domain=") and "if-domain" not in tr and "unless-domain" not in tr:
            dom = option[7:]
            if not dom:
                raise ValueError("empty domain")
            tr.update(scope(*domains(dom.replace("|", ","))))
        elif option == "match-case":
            tr["url-filter-is-case-sensitive"] = True
        else:
            # Dropping only an unrecognized constraint could widen a block.
            raise ValueError("unsupported modifier")
    if types:
        tr["resource-type"] = sorted(types)
    kind = "ignore-previous-rules" if allow else "block"
    return [action({"url-filter": expr, **tr}, kind) for expr in translate(body)]


def skip_disabled(s):
    body, opts = split(s)
    if "badfilter" not in opts:
        return None
    other = [o for o in opts if o != "badfilter"]
    return body + ("$" + ",".join(other) if other else "")


def css(selector):
    # Only simple, bounded class, id or attribute selectors. Nothing that can
    # fetch, match arbitrary text, execute a script or style the whole page.
    return bool(
        len(selector) <= 125
        and re.fullmatch(
            r"""(?:[a-zA-Z][a-zA-Z\d-]*)?(?:(?:[.#][A-Za-z_][\w-]*)|(?:\[[a-zA-Z][\w-]*(?:[*^$]?=["'][a-zA-Z0-9_./: ?&=-]+["'])?\]))+""",
            selector,
            re.ASCII,
        )
        and selector not in (".ad", "#ad", "[id]", "[class]")
        and not re.fullmatch(r"\[[^=]*\]", selector)
    )


def hiding_index(general, local, no_general, no_css):
    """Host-keyed, reversible *top-frame* styles, not request-time CSS.

    WebKit may already have attached a cosmetic list when the UI receives
    the main response. That can carry the previous site's choice through an
    in-page navigation. Keep block actions native, but select the very same
    bounded CSS subset on the committed main origin, independently of frames.
    """
    output = []

    def put(code, domains, value=""):
        hosts = sorted(d.removeprefix("*") for d in domains)
        if any(not HOST.fullmatch(h) for h in hosts):
            raise ValueError("invalid cosmetic scope")
        if value and not css(value):
            raise ValueError("unsafe cosmetic selector")
        output.append(code + ",".join(hosts) + "\t" + value + "\n")

    for d in sorted(no_css):
        put("!", [d])
    for d in sorted(no_general):
        put("?", [d])
    for rule in general:
        put("-", rule["trigger"].get("unless-domain", []), rule["action"]["selector"])
    for rule in local:
        put("+", rule["trigger"]["if-domain"], rule["action"]["selector"])
    return "".join(output).encode("ascii")


def build(folder):
    lines = list(inputs())
    disabled = {item for _, s in lines if (item := skip_disabled(s))}
    # CSS exceptions for a selector take priority. If a scope cannot be
    # expressed, omit that selector rather than broaden it across sites.
    exceptions = collections.defaultdict(set)
    for _, s in lines:
        if "#@#" in s:
            site, _, selector = s.partition("#@#")
            try:
                hosts, exclude = domains(site)
                exceptions[selector].update(hosts if hosts and not exclude else {"*"})
            except ValueError:
                exceptions[selector].add("*")
    stat = {k: collections.Counter() for k in LISTS}
    blocks, permits, local, general = [], [], [], []
    no_general, no_css, bypass = set(), set(), set()
    seen = set()
    for name, s in lines:
        count = stat[name]
        if s in seen or s in disabled or skip_disabled(s) is not None:
            count["duplicate_or_disabled"] += 1
            continue
        seen.add(s)
        match = COSMETIC.search(s)
        if match:
            if match.group() != "##":
                count["css_exception" if match.group() == "#@#" else "advanced_skipped"] += 1
                continue
            origins, _, selector = s.partition("##")
            try:
                pos, neg = domains(origins)
            except ValueError:
                count["css_scope_skipped"] += 1
                continue
            deny = exceptions.get(selector, set())
            if "*" in deny or (deny and pos) or not css(selector):
                count["css_skipped"] += 1
                continue
            limited = scope(pos, neg | deny)
            (local if pos else general).append(
                action({"url-filter": ".*", **limited}, "css-display-none", selector=selector)
            )
            count["css"] += 1
            continue
        match = re.fullmatch(r"@@\|\|([\w.-]+)\^\$(generichide|elemhide|document|genericblock)", s)
        if match and HOST.fullmatch(match[1]):
            mode = match[2]
            if mode in ("document", "genericblock"):
                bypass.add("*" + match[1])
            if mode != "genericblock":
                (no_general if mode == "generichide" else no_css).add("*" + match[1])
            count["site_exception"] += 1
            continue
        try:
            rules = network(s)
        except ValueError as err:
            count["skip: " + str(err)] += 1
            continue
        if s.startswith("@@"):
            count["allow"] += 1
            permits.extend(rules)
        else:
            count["block"] += 1
            blocks.extend(rules)

    def exempt(domains):
        return (
            [action({"url-filter": ".*", "if-domain": sorted(domains)}, "ignore-previous-rules")]
            if domains
            else []
        )

    requests = (
        blocks
        + permits
        + exempt(bypass)
        + [action({"url-filter": ".*", "resource-type": ["top-document"]}, "ignore-previous-rules")]
    )
    hiding = general + exempt(no_general) + local + exempt(no_css)
    folder.mkdir(exist_ok=True)
    for name, rules in [("network", requests), ("cosmetic", hiding)]:
        data = json.dumps(rules, separators=(",", ":"), ensure_ascii=True).encode()
        (folder / (name + ".json")).write_bytes(data)
        print(name, len(rules), len(data), hashlib.sha256(data).hexdigest())
    data = hiding_index(general, local, no_general, no_css)
    (folder / "hiding.map").write_bytes(data)
    print("hiding.map", len(data), hashlib.sha256(data).hexdigest())
    report = dict(
        global_css=len(general),
        scoped_css=len(local),
        blocks=len(blocks),
        permits=len(permits),
        bypass=len(bypass),
        css_exempt=len(no_css),
        generic_exempt=len(no_general),
        inputs=stat,
    )
    (folder / "coverage.json").write_text(json.dumps(report, indent=2, sort_keys=True) + "\n")
    return report


if __name__ == "__main__":
    build(Path(sys.argv[1]))
