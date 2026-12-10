"""rss — headlines from an RSS or Atom feed, as a bulleted list.

Options: url (https), count (1-15, default 5).
"""
import xml.etree.ElementTree as ET

from . import Section, Source, inline, register


@register
class Rss(Source):
    kind = "rss"
    every = 900

    def configure(self, options):
        self.url = self.option(options, "url", str)
        self.count = self.option(options, "count", int, 5)
        if not self.url.startswith("https://") or not 1 <= self.count <= 15:
            raise ValueError("rss: url must be https and count 1..15")

    def fetch(self, ctx):
        body = ctx.get(self.url, 1024 * 1024)
        if b"<!DOCTYPE" in body or b"<!ENTITY" in body:      # no entity expansion from a feed
            raise ValueError("rss: feed declares a DOCTYPE; refused")
        titles = []
        for node in ET.fromstring(body).iter():
            if node.tag.rsplit("}", 1)[-1] in ("item", "entry"):
                title = next((child.text for child in node if child.tag.rsplit("}", 1)[-1] == "title"), None)
                if title and title.strip():
                    titles.append(title)
        if not titles:
            raise ValueError("rss: no headlines in the feed")
        return Section("\n".join("- " + inline(title, 140) for title in titles[:self.count]), self.heading)
