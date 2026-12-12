/* Markdown for pushed cards (lumenos-push.py -> cards.json).
 *
 * parseMarkdown() turns text into a small tree; renderMarkdown() turns that tree into DOM
 * nodes with createElement/textContent. Pushed text is never parsed as HTML, so tags in a
 * card show up as literal characters. Links render as their text: a mirror has no pointer.
 *
 * Blocks: # headings, paragraphs, - / * / 1. lists (nesting by indent, - [x] tasks),
 * | pipe | tables | with :--: alignment, ``` fenced code, > quotes, --- rules.
 * Inline: **bold**, *italic* / _italic_, ~~strike~~, `code`, [text](url).
 * Styled spans: [text]{pulse #f47b20 #00a79d}. Words in the braces, in any order: one effect
 * (pulse = fades between the two colours, glow = soft halo) and up to two #rgb / #rrggbb
 * colours. Anything else in the braces is ignored; there is no way to pass CSS or a class.
 * Pictures: ![](thumb:N) shows the card's own picture N (card.thumbs, files the push service
 * saved beside the page). No other image syntax exists; a Markdown image URL is never loaded.
 */
import {el} from "./components.js";

const INLINE = /(`+)([^`]+?)\1|\*\*(.+?)\*\*|__(.+?)__|~~(.+?)~~|\*([^*\s](?:[^*]*[^*\s])?)\*|(?<![A-Za-z0-9])_([^_\s](?:[^_]*[^_\s])?)_(?![A-Za-z0-9])|\[([^\]]+)\]\{([^}\n]{0,60})\}|\[([^\]]+)\]\([^)\s]*\)|!\[\]\(thumb:(\d{1,2})\)/;
const EFFECTS = ["pulse", "glow"];

export function spanStyle(words) {
  const style = {};
  for (const word of String(words).trim().split(/\s+/)) {
    if (EFFECTS.includes(word)) style.fx ??= word;
    else if (/^#(?:[0-9a-fA-F]{3}|[0-9a-fA-F]{6})$/.test(word) && (style.colors ??= []).length < 2) style.colors.push(word.toLowerCase());
  }
  return style;
}

export function parseInline(text, style = {}) {
  const out = [];
  const push = (value, extra = {}) => { if (value) out.push({text: value, ...style, ...extra}); };
  let rest = String(text).replace(/\\([\\`*_{}\[\]()#+\-.!|~>])/g, (_, c) => "\u0001" + c.charCodeAt(0) + "\u0002");
  const plain = (value) => value.replace(/\u0001(\d+)\u0002/g, (_, code) => String.fromCharCode(+code));
  while (rest) {
    const match = INLINE.exec(rest);
    if (!match) { push(plain(rest)); break; }
    push(plain(rest.slice(0, match.index)));
    if (match[2] !== undefined) push(plain(match[2]), {code: true});
    else if (match[3] !== undefined || match[4] !== undefined) out.push(...parseInline(plain(match[3] ?? match[4]), {...style, bold: true}));
    else if (match[5] !== undefined) out.push(...parseInline(plain(match[5]), {...style, strike: true}));
    else if (match[6] !== undefined || match[7] !== undefined) out.push(...parseInline(plain(match[6] ?? match[7]), {...style, italic: true}));
    else if (match[8] !== undefined) out.push(...parseInline(plain(match[8]), {...style, ...spanStyle(plain(match[9]))}));
    else if (match[11] !== undefined) out.push({text: "", thumb: Number(match[11])});
    else out.push(...parseInline(plain(match[10]), style));
    rest = rest.slice(match.index + match[0].length);
  }
  return out;
}

function tableCells(line) {
  const cells = line.trim().replace(/^\|/, "").replace(/\|$/, "").split(/(?<!\\)\|/);
  return cells.map((cell) => cell.trim().replace(/\\\|/g, "|"));
}
const isTableRule = (line) => /^\s*\|?\s*:?-{1,}:?\s*(\|\s*:?-{1,}:?\s*)*\|?\s*$/.test(line) && line.includes("-");
const LIST = /^(\s*)([-*+]|\d{1,9}[.)])\s+(.*)$/;

export function parseMarkdown(source, limits = {blocks: 200}) {
  const lines = String(source).replace(/\r\n?/g, "\n").replace(/\t/g, "    ").split("\n");
  const blocks = [];
  let i = 0;
  const starts = (line) => /^\s*(#{1,6}\s|```|>|([-*_])(\s*\2){2,}\s*$)/.test(line) || LIST.test(line);
  while (i < lines.length && blocks.length < limits.blocks) {
    const line = lines[i];
    if (!line.trim()) { i++; continue; }
    const fence = /^\s*```/.test(line);
    if (fence) {
      const body = [];
      for (i++; i < lines.length && !/^\s*```\s*$/.test(lines[i]); i++) body.push(lines[i]);
      i++;
      blocks.push({type: "code", text: body.join("\n")});
      continue;
    }
    const heading = /^\s*(#{1,6})\s+(.*?)\s*#*\s*$/.exec(line);
    if (heading) { blocks.push({type: "heading", level: heading[1].length, inline: parseInline(heading[2])}); i++; continue; }
    if (/^\s*([-*_])(\s*\1){2,}\s*$/.test(line)) { blocks.push({type: "rule"}); i++; continue; }
    if (line.includes("|") && i + 1 < lines.length && isTableRule(lines[i + 1]) && lines[i + 1].includes("|")) {
      const head = tableCells(line);
      const align = tableCells(lines[i + 1]).map((cell) =>
        cell.startsWith(":") && cell.endsWith(":") ? "center" : cell.endsWith(":") ? "right" : "left");
      const rows = [];
      for (i += 2; i < lines.length && lines[i].trim() && lines[i].includes("|"); i++) {
        const cells = tableCells(lines[i]);
        rows.push(head.map((_, column) => parseInline(cells[column] ?? "")));
      }
      blocks.push({type: "table", align: head.map((_, column) => align[column] ?? "left"), head: head.map((cell) => parseInline(cell)), rows});
      continue;
    }
    if (/^\s*>/.test(line)) {
      const body = [];
      for (; i < lines.length && /^\s*>/.test(lines[i]); i++) body.push(lines[i].replace(/^\s*>\s?/, ""));
      blocks.push({type: "quote", inline: parseInline(body.join(" "))});
      continue;
    }
    const item = LIST.exec(line);
    if (item) {
      const ordered = /\d/.test(item[2]), items = [], base = item[1].length;
      for (; i < lines.length; i++) {
        const next = LIST.exec(lines[i]);
        if (next) {
          const task = /^\[( |x|X)\]\s+(.*)$/.exec(next[3]);
          items.push({depth: Math.min(3, Math.max(0, Math.floor((next[1].length - base) / 2))),
            checked: task ? task[1] !== " " : null, inline: parseInline(task ? task[2] : next[3])});
        } else if (lines[i].trim() && /^\s+/.test(lines[i]) && items.length) {
          items[items.length - 1].inline.push(...parseInline(" " + lines[i].trim()));
        } else break;
      }
      blocks.push({type: "list", ordered, items});
      continue;
    }
    const body = [line.trim()];
    for (i++; i < lines.length && lines[i].trim() && !starts(lines[i]); i++) body.push(lines[i].trim());
    blocks.push({type: "paragraph", inline: parseInline(body.join(" "))});
  }
  return blocks;
}

function inlineNodesWith(inline, thumbs = []) {
  return inline.map((span) => {
    if (span.thumb !== undefined) return thumbs[span.thumb] ? el("img", {class: "thumb", src: thumbs[span.thumb], alt: ""}) : null;
    let node = span.code ? el("code", {}, span.text) : document.createTextNode(span.text);
    for (const [flag, tag] of [["bold", "strong"], ["italic", "em"], ["strike", "s"]]) if (span[flag]) node = el(tag, {}, node);
    if (span.fx || span.colors) {
      node = el("span", {class: "fx" + (span.fx ? " fx-" + span.fx : "")}, node);
      (span.colors ?? []).forEach((colour, index) => node.style.setProperty("--c" + (index + 1), colour));   // validated hex only
    }
    return node;
  });
}

export function renderMarkdown(source, thumbs = []) {
  const inlineNodes = (inline) => inlineNodesWith(inline, thumbs);
  return parseMarkdown(source).map((block) => {
    switch (block.type) {
      case "heading": return el("h" + Math.min(4, block.level + 1), {}, inlineNodes(block.inline));
      case "rule": return el("hr");
      case "code": return el("pre", {}, el("code", {}, block.text));
      case "quote": return el("blockquote", {}, inlineNodes(block.inline));
      case "list": {
        // In a list where any line has a picture, a line without one gets an empty frame the same
        // size, so every line starts at the same place and no bullet sits among the pictures.
        const pictured = (item) => item.inline.some((span) => span.thumb !== undefined && thumbs[span.thumb]);
        const framed = block.items.some(pictured);
        return el(block.ordered ? "ol" : "ul", {class: framed ? "pictured" : null}, block.items.map((item) =>
          el("li", {class: [item.depth ? "depth-" + item.depth : "", item.checked === null ? "" : "task"].filter(Boolean).join(" ") || null},
            framed ? [inlineNodes(item.inline.filter((span) => span.thumb !== undefined && thumbs[span.thumb]).slice(0, 1)),
                      pictured(item) ? null : el("span", {class: "thumb empty", "aria-hidden": "true"}),
                      el("span", {class: "line"}, inlineNodes(item.inline.filter((span) => span.thumb === undefined)))]
              : [item.checked === null ? null : el("span", {class: "check", "aria-hidden": "true"}, item.checked ? "☑" : "☐"), inlineNodes(item.inline)])));
      }
      case "table": return el("table", {}, [
        el("thead", {}, el("tr", {}, block.head.map((cell, column) => el("th", {class: block.align[column]}, inlineNodes(cell))))),
        el("tbody", {}, block.rows.map((row) => el("tr", {}, row.map((cell, column) => el("td", {class: block.align[column]}, inlineNodes(cell)))))),
      ]);
      default: return el("p", {}, inlineNodes(block.inline));
    }
  });
}

/* The cards to show now, from a cards.json record: fresh file, unexpired, well-formed. */
export function liveCards(record, nowMs = Date.now(), maxAgeMs = 120_000) {
  if (!record || record.ok !== true || !Number.isFinite(record.ts) || !Array.isArray(record.cards)) return [];
  if (Math.abs(nowMs - record.ts * 1000) > maxAgeMs) return [];           // the push service stopped: show nothing stale
  return record.cards.filter((card) => card && typeof card.id === "string" && typeof card.markdown === "string" &&
    (card.expires === null || (Number.isFinite(card.expires) && card.expires * 1000 > nowMs)))
    .map((card) => ({id: card.id, title: typeof card.title === "string" ? card.title.slice(0, 120) : "", markdown: card.markdown.slice(0, 16384),
      // only a file the push service saved beside the page; never a remote or data: URL from the card
      image: typeof card.image === "string" && /^card-assets\/[A-Za-z0-9._-]{1,64}\.(png|jpg|webp|gif)\?v=\d{1,12}$/.test(card.image) && !card.image.includes("..") ? card.image : null,
      // same rule for pictures: the card's own folder under card-assets/, nothing else; a bad entry is a gap, not a shift
      thumbs: Array.isArray(card.thumbs) ? card.thumbs.slice(0, 16).map((path) => typeof path === "string" &&
        path.startsWith("card-assets/" + card.id + ".thumbs/") && /^card-assets\/[A-Za-z0-9._-]{1,64}\.thumbs\/\d{1,2}\.(png|jpg|webp|gif)\?v=\d{1,12}$/.test(path) &&
        !path.includes("..") ? path : null) : []}));
}
