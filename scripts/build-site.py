#!/usr/bin/env python3
"""Build the website into _site/: the homepage from site/ and the wiki from docs/.

The wiki's sidebar is docs/README.md: its headings are the groups, its links
the pages, except those in HIDDEN. Fails when a link or anchor leads nowhere, or when a page under
docs/ is missing from docs/README.md.

    python3 -m pip install -r scripts/requirements-site.txt
    python3 scripts/build-site.py
"""
import hashlib
import json
import os
import posixpath
import re
import shutil
import sys
import urllib.request
from html import escape, unescape
from html.parser import HTMLParser
from pathlib import Path

from markdown_it import MarkdownIt

ROOT = Path(__file__).resolve().parent.parent
DOCS = ROOT / "docs"
OUT = ROOT / "_site"
REPO = "https://github.com/Jackolix/DoubleCheck"

# Draws the diagrams. Served from the website itself, so that reading the wiki
# sends nothing to a third party.
MERMAID_URL = "https://cdn.jsdelivr.net/npm/mermaid@12.4.1/dist/mermaid.min.js"
MERMAID_SHA256 = "9b5293fd4b93ee841010d1089147c585d2a29a7f9605070d2a0d8d3c32f90820"

# Not on the website: multi-tenant hosting is not tested enough yet to offer it.
# Links to these pages go to GitHub.
HIDDEN = {"docs/deployment/cloud.md"}

md = MarkdownIt("commonmark", {"html": False}).enable(["table", "strikethrough"])
errors = []


def read(source):
    """A page's Markdown; docs/README.md without its entries for hidden pages."""
    text = (ROOT / source).read_text("utf-8")
    if source == "docs/README.md":
        hidden = [f"]({posixpath.relpath(page, 'docs')})" for page in HIDDEN]
        text = "".join(line for line in text.splitlines(True) if not any(h in line for h in hidden))
    return text


def slug(text, used):
    """The anchor GitHub gives a heading, so links work there and here."""
    base = re.sub(r"[^\w\- ]", "", text.strip().lower()).replace(" ", "-")
    name, n = base, 0
    while name in used:
        n += 1
        name = f"{base}-{n}"
    used.add(name)
    return name


def plain(inline):
    """The text of an inline token without its markup."""
    return "".join(
        " " if t.type in ("softbreak", "hardbreak") else t.content
        for t in inline.children or []
    )


def target(source):
    """docs/guides/policies.md -> guides/policies.html, docs/README.md -> index.html"""
    path = posixpath.relpath(source, "docs")
    if posixpath.basename(path) == "README.md":
        return posixpath.join(posixpath.dirname(path), "index.html")
    return path[: -len(".md")] + ".html"


def link(href, source):
    """A link of a Markdown file as it has to be on the website."""
    if re.match(r"[a-z]+:", href) or href.startswith("#"):
        return href
    path, _, anchor = href.partition("#")
    path = posixpath.normpath(posixpath.join(posixpath.dirname(source), path))
    if not (ROOT / path).exists():
        errors.append(f"{source}: {href} does not exist")
    anchor = f"#{anchor}" if anchor else ""
    if path.startswith("docs/") and path.endswith(".md") and path not in HIDDEN:
        here = posixpath.dirname(target(source))
        return posixpath.relpath(target(path), here or ".") + anchor
    kind = "tree" if (ROOT / path).is_dir() else "blob"
    return f"{REPO}/{kind}/main/{path}{anchor}"


def picture(token, source):
    """An image of docs/images, with its dark version where there is one (name-light.png, name-dark.png)."""
    file = posixpath.normpath(posixpath.join(posixpath.dirname(source), token.attrGet("src")))
    if not file.startswith("docs/images/") or not (ROOT / file).exists():
        errors.append(f"{source}: {token.attrGet('src')} is not an image in docs/images")
    here = posixpath.dirname(f"wiki/{target(source)}")
    src = posixpath.relpath(posixpath.relpath(file, "docs"), here)
    html = f'<img src="{escape(src)}" loading="lazy" alt="{escape(token.content)}">'
    dark = re.sub(r"-light(\.\w+)$", r"-dark\1", file)
    if dark != file and (ROOT / dark).exists():
        srcset = posixpath.join(posixpath.dirname(src), posixpath.basename(dark))
        html = f'<source media="(prefers-color-scheme: dark)" srcset="{escape(srcset)}">{html}'
    return f"<picture>{html}</picture>"


def navigation():
    """[(group, [(title, source)])] from docs/README.md"""
    groups, tokens = [], md.parse(read("docs/README.md"))
    for i, token in enumerate(tokens):
        if token.type == "heading_open" and token.tag == "h2":
            groups.append((plain(tokens[i + 1]), []))
        elif token.type == "inline" and groups:
            href = None
            for child in token.children:
                if child.type == "link_open":
                    href, title = child.attrGet("href"), ""
                elif child.type == "link_close":
                    if re.match(r"[^:#]+\.md$", href):
                        groups[-1][1].append((title, posixpath.normpath(f"docs/{href}")))
                    href = None
                elif href:
                    title += child.content
    return groups


def render(source):
    """The page's title, HTML, headings [(level, text, anchor)] and search entries."""
    tokens = md.parse(read(source))
    title, used, headings = "", set(), []
    sections = [{"heading": "", "anchor": "", "text": []}]
    for i, token in enumerate(tokens):
        if token.type == "heading_open":
            text = plain(tokens[i + 1])
            anchor = slug(text, used)
            token.attrSet("id", anchor)
            if token.tag == "h1":
                title = text
            else:
                headings.append((int(token.tag[1]), text, anchor))
                sections.append({"heading": text, "anchor": anchor, "text": []})
        elif token.type == "inline":
            if tokens[i - 1].type != "heading_open":
                sections[-1]["text"].append(re.sub(r"^\[![A-Z]+\] ", "", plain(token)))
            for child in token.children:
                if child.type == "link_open":
                    child.attrSet("href", link(child.attrGet("href"), source))
                elif child.type == "image":
                    child.content = picture(child, source)
                    child.type = "html_inline"
        elif token.type == "fence" and token.info != "mermaid":
            sections[-1]["text"].append(token.content)
    html = md.renderer.render(tokens, md.options, {})
    # GitHub's notes: > [!WARNING]
    html = re.sub(
        r"<blockquote>\n<p>\[!([A-Z]+)\]\n",
        lambda note: f'<blockquote class="note"><p><strong>{note[1].capitalize()}</strong></p>\n<p>',
        html,
    )
    # Paths and setting names in a table may wrap after a separator.
    html = re.sub(
        r"<td.*?</td>",
        lambda td: re.sub(
            r"<code>.*?</code>", lambda c: re.sub(r"([\\/_])(?!code>)", r"\1<wbr>", c[0]), td[0], flags=re.S
        ),
        html,
        flags=re.S,
    )
    html = html.replace("<table>", '<div class="table"><table>').replace("</table>", "</table></div>")
    html = html.replace('<pre><code class="language-mermaid">', '<pre class="mermaid"><code>')
    html = re.sub(r"<pre><code.*?</code></pre>", r'<div class="command">\g<0></div>', html, flags=re.S)
    html = html.replace("<pre><code", '<pre tabindex="0"><code')
    return title, html, headings, sections


def page(source, title, html, headings, groups, order):
    out = target(source)
    up = "../" * out.count("/")  # to wiki/
    here = posixpath.dirname(out) or "."

    def href(other):
        return posixpath.relpath(target(other), here)

    current = ' aria-current="page"'
    sidebar = "".join(
        f"<h2>{escape(group)}</h2><ul>"
        + "".join(
            f'<li><a href="{href(s)}"{current if s == source else ""}>{escape(t)}</a></li>' for t, s in pages
        )
        + "</ul>"
        for group, pages in groups
        if pages
    )
    contents = [h for h in headings if h[0] <= 3]
    toc = ""
    if len(contents) > 2 and source != "docs/README.md":
        toc = '<nav class="toc" aria-label="On this page"><h2>On this page</h2><ul>' + "".join(
            f'<li class="l{level}"><a href="#{anchor}">{escape(text)}</a></li>' for level, text, anchor in contents
        ) + "</ul></nav>"
    sources = [s for _, s in order]
    steps = ""
    if source in sources:
        i = sources.index(source)
        if i > 0:
            steps += f'<a href="{href(sources[i - 1])}"><span>Previous</span>{escape(order[i - 1][0])}</a>'
        if i + 1 < len(order):
            steps += f'<a class="next" href="{href(sources[i + 1])}"><span>Next</span>{escape(order[i + 1][0])}</a>'
    diagrams = f'<script src="{up}../mermaid.min.js" defer></script>' if 'class="mermaid"' in html else ""
    mark = '<path d="M5.5 17l4.5 4.5 9-11"/><path class="second" d="M14.5 21.5l9-11"/>'
    return f"""<!doctype html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>{escape(title)} - DoubleCheck wiki</title>
<meta name="color-scheme" content="light dark">
<link rel="icon" type="image/svg+xml" href="{up}../favicon.svg">
<link rel="stylesheet" href="{up}../style.css">
<link rel="stylesheet" href="{up}../wiki.css">
{diagrams}<script src="{up}../site.js" type="module"></script>
</head>
<body class="wiki" data-wiki="{up or './'}">
<a class="skip" href="#main">Skip to content</a>
<header class="pine"><nav aria-label="Main">
<a class="brand" href="{up}../"><svg class="mark" aria-hidden="true" viewBox="4 8 21 16" width="34" height="26">{mark}</svg>DoubleCheck</a>
<ul><li><a href="{up}index.html">Wiki</a></li><li><a href="{REPO}/releases/latest">Download</a></li><li><a href="{REPO}">GitHub</a></li></ul>
</nav></header>
<div class="columns">
<div class="side">
<form class="search" role="search" action="{up}index.html"><label for="q">Search the wiki</label><input id="q" name="q" type="search" autocomplete="off"></form>
<details open><summary>All pages</summary><nav aria-label="Wiki">{sidebar}</nav></details>
</div>
<main id="main"><div class="results" hidden></div><article>
{html}
<footer class="end"><div class="steps-nav">{steps}</div><p><a href="{REPO}/blob/main/{source}">View this page on GitHub</a></p></footer>
</article></main>
{toc}
</div>
</body>
</html>
"""


class Links(HTMLParser):
    def __init__(self, text):
        super().__init__()
        self.ids, self.hrefs = set(), []
        self.feed(text)

    def handle_starttag(self, tag, attrs):
        attrs = dict(attrs)
        self.ids.add(attrs.get("id"))
        self.hrefs += [attrs[a] for a in ("href", "src", "srcset") if attrs.get(a)]


def check():
    """Every local link of every page leads to a file and an anchor that exist."""
    pages = {p: Links(p.read_text("utf-8")) for p in OUT.rglob("*.html")}
    for path, links in pages.items():
        for href in links.hrefs:
            if re.match(r"[a-z]+:", href):
                continue
            file, _, anchor = unescape(href).partition("#")
            file = file.partition("?")[0]
            to = Path(os.path.normpath(path.parent / file)) if file else path
            if to.is_dir():
                to = to / "index.html"
            if not to.exists() or (anchor and anchor not in pages[to].ids):
                errors.append(f"{path.relative_to(OUT)}: {href} leads nowhere")


def mermaid():
    cached = ROOT / ".cache" / f"mermaid-{MERMAID_SHA256[:12]}.js"
    if not cached.exists():
        with urllib.request.urlopen(MERMAID_URL, timeout=60) as response:
            data = response.read()
        if hashlib.sha256(data).hexdigest() != MERMAID_SHA256:
            sys.exit(f"{MERMAID_URL} is not the expected file")
        cached.parent.mkdir(exist_ok=True)
        cached.write_bytes(data)
    shutil.copy(cached, OUT / "mermaid.min.js")


def main():
    shutil.rmtree(OUT, ignore_errors=True)
    shutil.copytree(ROOT / "site", OUT)
    shutil.copytree(DOCS / "images", OUT / "images")
    mermaid()

    groups = navigation()
    order = [entry for _, pages in groups for entry in pages]
    listed = {source for _, source in order} | {"docs/README.md"}
    index = []
    for file in sorted(DOCS.rglob("*.md")):
        source = file.relative_to(ROOT).as_posix()
        if source in HIDDEN:
            continue
        if source not in listed:
            errors.append(f"{source} is not linked in docs/README.md")
        title, html, headings, sections = render(source)
        out = OUT / "wiki" / target(source)
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_text(page(source, title, html, headings, groups, order), "utf-8")
        if source != "docs/README.md":
            for s in sections:
                text = re.sub(r"\s+", " ", " ".join(s["text"])).strip()
                if text or s["heading"]:
                    anchor = f"#{s['anchor']}" if s["anchor"] else ""
                    index.append({"page": title, "heading": s["heading"], "url": target(source) + anchor, "text": text})
    (OUT / "wiki" / "search.json").write_text(json.dumps(index, ensure_ascii=False), "utf-8")

    check()
    if errors:
        sys.exit("\n".join(sorted(set(errors))))
    print(f"{OUT.relative_to(ROOT)}: homepage and {len(listed)} wiki pages")


if __name__ == "__main__":
    main()
