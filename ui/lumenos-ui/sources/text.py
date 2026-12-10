"""text — fixed Markdown from the config. For a note, or a heading between other sources."""
from . import Section, Source, register


@register
class Text(Source):
    kind = "text"
    every = 3600

    def configure(self, options):
        self.markdown = self.option(options, "markdown", str)
        if not self.markdown.strip():
            raise ValueError("text: markdown is empty")

    def fetch(self, ctx):
        return Section(self.markdown, self.heading)
