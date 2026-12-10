"""stocks — last price and the day's change for a few symbols.

Options: symbols (1-8 Yahoo Finance symbols, e.g. ["^GSPC", "AAPL"]).
Uses Yahoo's chart endpoint: no key, but unofficial and unsupported, so it can
change or refuse without notice. One request per symbol.
"""
import re
import urllib.parse

from . import Section, Source, cell, register

UP, DOWN = "#3ddc84", "#ff6b6b"


@register
class Stocks(Source):
    kind = "stocks"
    every = 600

    def configure(self, options):
        self.symbols = self.option(options, "symbols", list)
        if not 1 <= len(self.symbols) <= 8 or not all(isinstance(s, str) and re.fullmatch(r"[A-Za-z0-9^.=-]{1,12}", s) for s in self.symbols):
            raise ValueError("stocks: symbols is a list of 1-8 ticker symbols")

    def fetch(self, ctx):
        rows = []
        for symbol in self.symbols:
            data = ctx.get_json("https://query1.finance.yahoo.com/v8/finance/chart/%s?range=1d&interval=1d"
                                % urllib.parse.quote(symbol, safe=""), 256 * 1024)
            meta = data["chart"]["result"][0]["meta"]
            price, previous = meta["regularMarketPrice"], meta["chartPreviousClose"]
            if type(price) not in (int, float) or type(previous) not in (int, float) or previous <= 0:
                raise ValueError("stocks: no price for " + symbol)
            change = (price - previous) / previous * 100
            rows.append("| %s | %s | [%+.2f%%]{%s} |" % (
                cell(meta.get("shortName") or symbol, 28), format(price, ",.2f"), change, UP if change >= 0 else DOWN))
        return Section("| | Price | Day |\n|:--|--:|--:|\n" + "\n".join(rows), self.heading)
