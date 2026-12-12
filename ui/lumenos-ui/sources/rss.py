"""rss — headlines from an RSS or Atom feed, as a bulleted list.

Options: url (https), count (1-15, default 5), thumbnails (true/false, default false).

With thumbnails, each headline gets the story's picture when the feed names one:
media:thumbnail, media:content or an image enclosure, else the first <img> in the
item's HTML (content:encoded / description). Only https pictures are fetched, at most
MAX_THUMB bytes each and checked by signature; a story whose picture is missing, too
big, too small to be a photo or fails to load is shown without one. Tracking pixels
(an <img> whose path names a tracker or pixel) are never fetched. Image CDNs that resize on request are asked
for a small copy (see small_url), so a full-size photo is never downloaded.
"""
import html
import re
import urllib.parse
import xml.etree.ElementTree as ET

from . import MAX_THUMB, Section, Source, image_kind, inline, register

IMG_SRC = re.compile(r"""<img\b[^>]*?\bsrc\s*=\s*["']([^"']+)["']""", re.I)
TRACKER = re.compile(r"(^|[/._-])(tracking|tracker|pixel|beacon|spacer)([/._-]|$)", re.I)
THUMB_BOX = (320, 214)
MIN_THUMB = 1024               # bytes: anything smaller is a spacer or a 1x1 pixel, not a photo


def local(tag):
    return tag.rsplit("}", 1)[-1]


def picture_url(item):
    """The https URL of an item's picture, or None."""
    found = []
    for child in item.iter():
        name, attrs = local(child.tag), child.attrib
        if name == "thumbnail" and attrs.get("url"):
            found.append((0, attrs["url"]))
        elif name == "content" and attrs.get("url") and (
                attrs.get("medium") == "image" or attrs.get("type", "").startswith("image/")):
            found.append((1, attrs["url"]))
        elif name == "enclosure" and attrs.get("url") and attrs.get("type", "").startswith("image/"):
            found.append((2, attrs["url"]))
        elif name in ("encoded", "description", "summary", "content") and child.text:
            found.extend((3, html.unescape(src)) for src in IMG_SRC.findall(child.text))
    for _, url in sorted(found, key=lambda entry: entry[0]):
        url = url.strip()
        parts = urllib.parse.urlsplit(url)
        if parts.scheme == "https" and not TRACKER.search(parts.path):
            return url
    return None


def small_url(url):
    """Ask a resizing image CDN for a thumbnail-sized copy; other URLs are unchanged.
    Brightspot (NPR and others): .../dims3/.../resize/WxH!/... -> .../resize/320x214/..."""
    parts = urllib.parse.urlsplit(url)
    if parts.hostname and parts.hostname.endswith("brightspotcdn.com") and "/dims3/" in parts.path:
        path = re.sub(r"/resize/\d+x\d+!?/", "/resize/%dx%d/" % THUMB_BOX, parts.path)
        return urllib.parse.urlunsplit(parts._replace(path=path))
    return url


@register
class Rss(Source):
    kind = "rss"
    every = 900

    def configure(self, options):
        self.url = self.option(options, "url", str)
        self.count = self.option(options, "count", int, 5)
        self.thumbnails = self.option(options, "thumbnails", bool, False)
        if not self.url.startswith("https://") or not 1 <= self.count <= 15:
            raise ValueError("rss: url must be https and count 1..15")

    def picture(self, ctx, item):
        url = picture_url(item)
        if url is None:
            return None
        try:
            data = ctx.get(small_url(url), MAX_THUMB)
        except Exception:                                  # a missing picture never costs the headline
            return None
        kind = image_kind(data)
        return (kind, data) if kind and len(data) >= MIN_THUMB else None

    def fetch(self, ctx):
        body = ctx.get(self.url, 1024 * 1024)
        if b"<!DOCTYPE" in body or b"<!ENTITY" in body:      # no entity expansion from a feed
            raise ValueError("rss: feed declares a DOCTYPE; refused")
        stories = []
        for node in ET.fromstring(body).iter():
            if local(node.tag) in ("item", "entry"):
                title = next((child.text for child in node if local(child.tag) == "title"), None)
                if title and title.strip():
                    stories.append((title, node))
        if not stories:
            raise ValueError("rss: no headlines in the feed")
        lines, thumbs = [], []
        for title, node in stories[:self.count]:
            picture = self.picture(ctx, node) if self.thumbnails else None
            if picture:
                thumbs.append(picture)
                lines.append("- ![](thumb:%d) %s" % (len(thumbs) - 1, inline(title, 140)))
            else:
                lines.append("- " + inline(title, 140))
        return Section("\n".join(lines), self.heading, tuple(thumbs))
