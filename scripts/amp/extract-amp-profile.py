#!/usr/bin/env python3
"""Per-capture TAS5806 amp DSP-table extractor (host-side, offline, fail-closed).

Reads a SAVED stock `boot_a` snapshot (from the lemonshatter backup), recovers the
vendor kernel's kallsyms, PROVES the amp role/replay-bound from the ACTUAL consumer
code (`tas5806_init_dsp_work`), and emits two role-named payloads + a manifest — or,
on any unmet gate, emits NOTHING but an `audio-unavailable.json` so mandatory
provisioning can continue.

It gates the *platform / consumer / grammar contract* from a reviewed board profile,
NOT the per-unit coefficient bytes (those legitimately vary). Payload hashes identify
what was recovered; they are not an input gate.

Role binding is proven, not inferred. The whole consumer function is gated by a RAW
function-byte fingerprint (the vendor code is identical across units of a build; only the
DSP data tables vary), so every branch/call displacement is retained — a flipped branch,
a B.NE-self hang, a redirected call or a swapped pointer all change the hash. On top of
that the tool decodes the I2C-address compare and its conditional-branch direction AND
target, resolves the `adrp`/`add` pointer at the EXACT control-flow landing (no forward
scan), binding client==0x2f → woofers / else → tweeters to the actual
`registers_woofers`/`registers_tweeters` symbol VAs; checks each path's replay stride(+2)/
bound(0xcbe) and a BACKWARD loop-back edge; and binds each `bl` call site to its exact
callee (`msleep`/`snd_soc_component_write`). The reviewed-profile fingerprint/call/role
fields are mandatory — the tool refuses to run with the gate absent.

Never opens a device, USB, eMMC/env; never executes the kernel/image. Input is an
immutable regular file. Contract: agent-mail/boot-diagnostic-20261205/amp-review/
host-extractor-contract.txt (codex).

Usage:
  extract-amp-profile.py --boot-a SNAP --profile P.json --out-dir DIR [--capture-id ID]
  extract-amp-profile.py --self-test
"""
import argparse, ast, hashlib, json, os, stat, struct, sys, tempfile, time
from pathlib import Path

TOOL_VERSION = "0.3.0"
HERE = Path(__file__).resolve().parent
VENDOR = HERE / "vendor" / "vmlinux_to_elf_kallsyms.py"


class Unsupported(Exception):
    """Any unmet precondition. Caught at top level -> fail closed, emit no payloads."""


class Usage(Exception):
    """Caller contract violation (e.g. a non-fresh out-dir). Does NOT write a marker
    into a destination that may already hold a generation."""


def die(reason):
    raise Unsupported(reason)


# =============================================================== source / header
MAX_SOURCE_BYTES = 256 << 20  # a stock boot_a capture is ~64 MiB; cap buffering

def read_immutable(path):
    fd = os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_CLOEXEC)
    try:
        st = os.fstat(fd)
        if not stat.S_ISREG(st.st_mode):
            die(f"source {path} is not a regular file")
        if st.st_size > MAX_SOURCE_BYTES:
            die(f"source {path} is {st.st_size} bytes > cap {MAX_SOURCE_BYTES}")
        data = b""
        while len(data) <= MAX_SOURCE_BYTES:
            chunk = os.read(fd, 1 << 20)
            if not chunk:
                break
            data += chunk
        return data
    finally:
        os.close(fd)


def parse_android(boot, prof):
    if len(boot) < 48:
        die(f"source too small to hold an Android boot header ({len(boot)} bytes)")
    if boot[:8] != b"ANDROID!":
        die("not an Android boot image (missing ANDROID! magic)")
    (ksize, _ka, rsize, _ra, _ss, _sa, _tags, page, hdrver, _os) = struct.unpack_from("<10I", boot, 8)
    src = prof["source"]["android_header"]
    if hdrver not in src["accept_header_versions"]:
        die(f"android header version {hdrver} not accepted by profile")
    if not (src["min_page_size"] <= page <= src["max_page_size"]) or (page & (page - 1)):
        die(f"implausible page_size {page}")
    koff = page
    if ksize <= 0 or koff + ksize > len(boot):
        die(f"kernel bounds out of file (off={koff} size={ksize} file={len(boot)})")
    return {"header_version": hdrver, "page_size": page, "kernel_offset": koff,
            "kernel_size": ksize, "ramdisk_size": rsize}


def verify_image(kernel, prof):
    ki = prof["source"]["kernel_image"]
    if len(kernel) < 64:
        die("kernel too small to hold an AArch64 Image header")
    if kernel[:2] == b"\x1f\x8b" or kernel[:4] == b"\x04\x22\x4d\x18":
        die("kernel appears compressed; this profile expects a raw AArch64 Image")
    if ki.get("require_image_magic") and kernel[56:60] != b"ARM\x64":
        die("decompressed kernel lacks AArch64 Image magic 'ARM\\x64' at 0x38")
    # honour the declared endianness instead of merely asserting it: AArch64 Image
    # header flags live at 0x18 (little-endian u64); bit 0 == 1 means a big-endian kernel.
    if ki.get("little_endian"):
        if struct.unpack_from("<Q", kernel, 0x18)[0] & 1:
            die("Image header flags mark a big-endian kernel; profile declares little-endian")


# =============================================================== kallsyms
def load_vendor_finder(kernel):
    src = VENDOR.read_text()
    tree = ast.parse(src)
    tree.body = [n for n in tree.body if not (
        isinstance(n, ast.ImportFrom) and n.module and n.module.startswith("vmlinux_to_elf."))]
    from types import SimpleNamespace
    ns = {"ArchitectureName": SimpleNamespace(aarch64="aarch64"), "__name__": "offline_kallsyms"}
    exec(compile(tree, str(VENDOR), "exec"), ns)
    Finder = ns["KallsymsFinder"]
    Finder.preprocess_uimage_header = lambda self: None
    Finder.preprocess_elf_rela_table = lambda self: setattr(self, "is_relocated", False)
    Finder.extract_db_information = lambda self: None

    def known_arch(self):
        self.is_64_bits = True
        self.is_big_endian = False
        self.elf_machine = 183
        self.architecture = "aarch64"
    Finder.guess_architecture = known_arch
    try:
        return Finder(kernel, bit_size=64)
    except Exception as e:
        die(f"kallsyms discovery failed: {e!r}")


def recover_symbols(kernel, prof):
    f = load_vendor_finder(kernel)
    ks = prof["kallsyms"]
    need = ["num_symbols", "has_base_relative", "has_absolute_percpu",
            "relative_base_address", "kallsyms_addresses_or_offsets__offset",
            "kallsyms_num_syms__offset", "kallsyms_names__offset",
            "kallsyms_markers__offset", "kallsyms_token_table__offset",
            "kallsyms_token_index__offset"]
    meta = {}
    for k in need:
        if not hasattr(f, k):
            die(f"parser missing attribute {k}")
        meta[k] = getattr(f, k)
    count = meta["num_symbols"]
    if not (ks["min_symbols"] <= count <= ks["max_symbols"]):
        die(f"implausible symbol count {count}")
    if ks["require_base_relative"] and not meta["has_base_relative"]:
        die("kallsyms is not base-relative (profile requires it)")
    if meta["has_absolute_percpu"] != ks["require_absolute_percpu"]:
        die("kallsyms absolute-percpu flag mismatch vs profile")

    base = meta["relative_base_address"]
    from collections import Counter
    try:
        tok_index = struct.unpack_from("<256H", kernel, meta["kallsyms_token_index__offset"])
        tokens = []
        for off in tok_index:
            p = meta["kallsyms_token_table__offset"] + off
            tokens.append(kernel[p:kernel.index(b"\0", p)])
        if len(tokens) != 256:
            die("token table != 256 entries")
        names_start = meta["kallsyms_names__offset"]
        pos = names_start
        addr_off = meta["kallsyms_addresses_or_offsets__offset"]
        symbols, seq, name_counts, markers_ok, maxname = {}, [], Counter(), 0, 0
        for i in range(count):
            if i % 256 == 0:
                mk = struct.unpack_from("<I", kernel, meta["kallsyms_markers__offset"] + 4 * (i // 256))[0]
                if mk != pos - names_start:
                    die(f"name marker mismatch at symbol {i}")
                markers_ok += 1
            n = kernel[pos]; pos += 1
            maxname = max(maxname, n)
            nm = b"".join(tokens[x] for x in kernel[pos:pos + n]).decode("ascii", "replace")[1:]
            pos += n
            addr = base + struct.unpack_from("<I", kernel, addr_off + 4 * i)[0]
            symbols[nm] = addr
            seq.append((nm, addr))
            name_counts[nm] += 1
    except Unsupported:
        raise
    except Exception as e:
        die(f"independent kallsyms decode failed: {e!r}")

    # independent cross-check: our full decoded sequence must equal the parser's
    fsyms = getattr(f, "symbols", None)
    if fsyms is None or len(fsyms) != count:
        die("parser symbol list missing or length mismatch")
    for i, s in enumerate(fsyms):
        if (s.name, s.virtual_address) != seq[i]:
            die(f"decoded sequence diverges from parser at index {i}")

    # requested symbols must each occur EXACTLY once (no ambiguous/duplicate evidence)
    requested = {prof["symbols"]["consumer"], *prof["symbols"]["roles"].values(),
                 *prof["consumer_cfg"]["call_symbols"]}
    for nm in requested:
        if name_counts.get(nm, 0) != 1:
            die(f"requested symbol {nm} occurs {name_counts.get(nm,0)}x (need exactly 1)")

    anc = ks["anchors"]
    if symbols.get(anc["text_symbol_equals_base"]) != base:
        die("_text != recovered base; base resolution unproven")
    banner = symbols.get(anc["banner_symbol"])
    if banner is None or not kernel[banner - base:].startswith(anc["banner_prefix"].encode()):
        die("linux_banner anchor/prefix mismatch")

    # relocation-grounded base proof (defeats a biased relative_base_address): the slot
    # just before num_syms must carry an R_AARCH64_RELATIVE whose addend == base.
    rstart = getattr(f, "elf64_rela_start", None)
    rend = getattr(f, "elf64_rela_end_excl", None)
    if rstart is None or rend is None or rend <= rstart or rend > len(kernel):
        die("cannot locate relocation table to ground the kernel base")
    base_slot = meta["kallsyms_num_syms__offset"] - 8
    if struct.unpack_from("<Q", kernel, base_slot)[0] != 0:
        die("base slot is not zero pre-relocation; unexpected base-storage mode")
    reloc_ok = False
    for p in range(rstart, rend - 23, 24):
        off, info, addend = struct.unpack_from("<QQQ", kernel, p)
        if off == base + base_slot:
            if (info & 0xffffffff) != 0x403 or addend != base:
                die(f"base-slot relocation wrong (type {info & 0xffffffff:#x}, addend {addend:#x})")
            reloc_ok = True
            break
    if not reloc_ok:
        die("no R_AARCH64_RELATIVE grounds the base slot")

    return symbols, base, {"num_symbols": count, "markers_verified": markers_ok,
                           "max_compressed_name": maxname, "base": hex(base),
                           "sequence_crosschecked": True, "base_relocation_verified": True}


# =============================================================== AArch64 decode
def _s(v, bits):
    return v - (1 << bits) if v & (1 << (bits - 1)) else v

def is_adrp(w):   return (w & 0x9f000000) == 0x90000000
def adrp_rd(w):   return w & 0x1f
def adrp_target(w, pc):
    imm = _s(((w >> 5) & 0x7ffff) << 2 | (w >> 29) & 0x3, 21)
    return (pc & ~0xfff) + (imm << 12)

def is_add_imm(w): return (w & 0xff800000) in (0x91000000, 0x91400000)
def add_rd(w):    return w & 0x1f
def add_rn(w):    return (w >> 5) & 0x1f
def add_imm(w):   return ((w >> 10) & 0xfff) << (12 if (w >> 22) & 1 else 0)

def is_bl(w):     return (w & 0xfc000000) == 0x94000000
def bl_target(w, pc): return pc + (_s(w & 0x3ffffff, 26) << 2)

def is_b(w):      return (w & 0xfc000000) == 0x14000000
def b_target(w, pc):  return pc + (_s(w & 0x3ffffff, 26) << 2)

def is_bcond(w):  return (w & 0xff000010) == 0x54000000
def bcond_cond(w):return w & 0xf
def bcond_target(w, pc): return pc + (_s((w >> 5) & 0x7ffff, 19) << 2)

def is_cmp_imm(w):  # SUBS Xn/Wn, #imm, with Rd==31 (xzr) -> cmp
    return (w & 0x7f800000) in (0x71000000, 0xf1000000) and (w & 0x1f) == 0x1f
def cmp_imm(w):   return (w >> 10) & 0xfff
def cmp_rn(w):    return (w >> 5) & 0x1f

def is_add_stride(w, reg=21):  # add Xreg, Xreg, #imm
    return is_add_imm(w) and add_rd(w) == reg and add_rn(w) == reg


def function_fingerprint(func):
    """sha256 of the RAW consumer-function bytes. The vendor consumer code is identical
    across units of the same kernel build (per-unit variance lives only in the DSP data
    tables, never the code), so no masking is needed — and masking PC-relative targets
    would hide branch/call tampering (a B.NE-self hang, a delay call redirected to
    component_write, a branch into the exit). Any change to the function's CFG, call
    targets, pointer construction or structure changes this hash. A different kernel
    build legitimately differs and requires its own reviewed profile + fingerprint."""
    return hashlib.sha256(func).hexdigest()


# =============================================================== consumer proof
def prove_consumer(kernel, symbols, base, prof):
    cc = prof["consumer_cfg"]
    csym = prof["symbols"]["consumer"]
    roles = prof["symbols"]["roles"]
    if csym not in symbols:
        die(f"consumer symbol {csym} not found")
    for role, sym in roles.items():
        if sym not in symbols:
            die(f"role symbol {sym} ({role}) not found")
    if len(set(roles.values())) != len(roles):
        die("role symbols not unique")
    for cs in cc["call_symbols"]:
        if cs not in symbols:
            die(f"call symbol {cs} not recovered")

    coff = symbols[csym] - base
    fn = cc["function"]; L = fn["length"]
    if coff < 0 or coff + L > len(kernel) or L % 4:
        die("consumer function out of kernel bounds / misaligned")
    func = kernel[coff:coff + L]

    # (1) HARD GATE: raw function-byte fingerprint pins the entire CFG/call/pointer code.
    # MANDATORY — a trusted reviewed profile must carry it; running without the gate is
    # refused (no test-only disabled-fingerprint path in production).
    fp = function_fingerprint(func)
    want_fp = fn.get("fingerprint_sha256")
    if not (isinstance(want_fp, str) and len(want_fp) == 64 and all(c in "0123456789abcdef" for c in want_fp)):
        die("profile consumer_cfg.function.fingerprint_sha256 missing/invalid — "
            "refusing to run without the mandatory function-fingerprint gate")
    if fp != want_fp:
        die(f"consumer function fingerprint mismatch (got {fp}, want {want_fp}) — unsupported build")

    insns = [(j, struct.unpack_from("<I", func, j)[0]) for j in range(0, L, 4)]
    byoff = {o: w for o, w in insns}

    def at(off):  # resolve a pointer-construction block that must START exactly at off
        w0 = byoff.get(off)
        if w0 is None or not is_adrp(w0) or adrp_rd(w0) != 22:
            die(f"expected adrp x22 at consumer+{off:#x} (control-flow target not a pointer block)")
        page = adrp_target(w0, base + coff + off)
        add_w = next((byoff[off + d] for d in (4, 8, 12)
                      if byoff.get(off + d) is not None and is_add_imm(byoff[off + d])
                      and add_rd(byoff[off + d]) == 22 and add_rn(byoff[off + d]) == 22), None)
        if add_w is None:
            die(f"pointer add(x22) not found at consumer+{off:#x}")
        return page + add_imm(add_w)

    # client-address compare + its conditional branch (direction + TARGET both checked)
    cmp_i = next((k for k, (o, w) in enumerate(insns)
                  if is_cmp_imm(w) and cmp_rn(w) != 21 and cmp_imm(w) == int(cc["client_compare_imm"], 16)), None)
    if cmp_i is None or cmp_i + 2 >= len(insns):
        die("client-address compare not found")
    o_b, w_b = insns[cmp_i + 1]
    if not is_bcond(w_b) or bcond_cond(w_b) != 0x1:
        die("expected b.ne after client compare")
    tgt_off = bcond_target(w_b, base + coff + o_b) - base - coff
    ft_off = insns[cmp_i + 2][0]
    if not (0 <= tgt_off < L):
        die("client branch target outside consumer function")

    # bind client==compare_imm (fall-through) -> woofers, b.ne target -> tweeters,
    # decoding the pointer at the EXACT control-flow landing (no forward scan)
    br = cc["branch_roles"]
    bind = {br["client_eq_compare"]: at(ft_off), br["else"]: at(tgt_off)}
    for role, sym in roles.items():
        if bind.get(role) != symbols[sym]:
            die(f"role binding failed: {role} -> {bind.get(role)} but {sym} == {symbols[sym]:#x}")

    # per-PATH block verification: each block has exactly the two expected bl targets,
    # the +2 stride, one #bound compare, and a BACKWARD loop-back b.ne into its own body
    bound = prof["replay"]["bound"]; stride = prof["replay"]["stride"]
    msleep = symbols[cc["call_symbols"][0]]; cwrite = symbols[cc["call_symbols"][1]]
    blocks = {"client_eq": (ft_off, tgt_off), "else": (tgt_off, L)}
    for name, (s, e) in blocks.items():
        if not (s < e <= L):
            die(f"{name} block range invalid")
        blk = [(o, w) for o, w in insns if s <= o < e]
        bls = {bl_target(w, base + coff + o) for o, w in blk if is_bl(w)}
        if {msleep, cwrite} != bls:
            die(f"{name} block call targets {sorted(hex(x) for x in bls)} != "
                f"exactly {{msleep,{cc['call_symbols'][1]}}}")
        if not any(is_add_stride(w, 21) and add_imm(w) == stride for o, w in blk):
            die(f"{name} block missing +{stride} index stride")
        bcmp = [(o, w) for o, w in blk if is_cmp_imm(w) and cmp_rn(w) == 21]
        if len(bcmp) != 1 or cmp_imm(bcmp[0][1]) != bound:
            die(f"{name} block replay-bound check failed")
        o_bc = bcmp[0][0]
        w_lb = byoff.get(o_bc + 4)
        if not (w_lb is not None and is_bcond(w_lb) and bcond_cond(w_lb) == 0x1):
            die(f"{name} block: expected b.ne loop-back after bound compare")
        lb = bcond_target(w_lb, base + coff + o_bc + 4) - base - coff
        if not (s <= lb < o_bc):
            die(f"{name} block loop-back target {lb:#x} is not a backward branch into the body")

    # per-SITE call binding: each enumerated offset must be a BL to its exact expected
    # symbol. A set/multiset does not say which site does which op; this binds site->target
    # so a delay call redirected to component_write (or vice versa) is rejected even though
    # the per-block set is unchanged. (The raw fingerprint already pins these bytes; this is
    # the explicit semantic proof codex asked for, and populates the audit record.)
    call_sites = {}
    for off_s, symname in cc.get("call_sites", {}).items():
        o = int(off_s, 16); w = byoff.get(o)
        if w is None or not is_bl(w):
            die(f"expected BL at consumer+{o:#x} (call-site {off_s})")
        if symname not in symbols or bl_target(w, base + coff + o) != symbols[symname]:
            die(f"call site consumer+{o:#x} does not target {symname}")
        call_sites[off_s] = symname

    return {"consumer_file_offset": hex(coff), "function_length": L,
            "function_fingerprint_sha256": fp,
            "role_binding": {r: hex(v) for r, v in bind.items()},
            "client_branch_target": hex(tgt_off), "replay_bound": bound,
            "call_sites": call_sites,
            "call_targets_per_block": {"msleep": hex(msleep), cc["call_symbols"][1]: hex(cwrite)}}


# =============================================================== grammar
def check_grammar(blob, prof):
    g = prof["grammar"]
    if g["require_even_length"] and len(blob) % g["record_size"]:
        die("payload length not a whole number of records")
    if g.get("require_start_book_page_zero") and blob[:2] != b"\x00\x00":
        die("payload does not start at page 0")
    book = page = delays = 0
    i = 0
    while i < len(blob):
        reg, val = blob[i], blob[i + 1]
        if reg == g["delay_opcode"]:
            delays += 1
            if val > g["max_delay_ms"]:
                die(f"delay {val}ms exceeds max")
        elif reg <= g["max_register_address"]:
            if reg == 0x00:
                page = val
            elif reg == 0x7F and page == 0:
                book = val
        else:
            die(f"unsupported pseudo-op/register {reg:#04x} at offset {i} "
                f"(only regs 0x00..{g['max_register_address']:#04x} + delay {g['delay_opcode']:#04x} allowed)")
        i += 2
    if delays > g["max_delay_records"]:
        die(f"too many delay records ({delays})")
    if g.get("require_end_book_page_zero") and (book != 0 or page != 0):
        die(f"payload does not end at book0/page0 (book={book} page={page})")
    return {"delay_records": delays, "final_book": book, "final_page": page,
            "register_write_records": len(blob) // 2 - delays}


# =============================================================== extraction / publish
def extract(boot_path, profile_path, out_dir, capture_id=None):
    # ATOMIC OWNERSHIP CLAIM — the very first side effect, before the profile is even read.
    # Creating the destination fails if it already exists, so ONLY the attempt that created
    # a directory may ever write a generation OR a failure marker into it. A usage error, a
    # malformed profile, or any other failure can therefore never mutate another attempt's
    # output: a pre-existing directory (success- or failure-occupied) raises Usage here and
    # no error handler runs against it. This is a real atomic claim, not an exists()/glob peek.
    outp = Path(out_dir)
    try:
        outp.mkdir(parents=True, exist_ok=False)
    except FileExistsError:
        raise Usage(f"out-dir {out_dir} already exists; use a fresh per-capture destination "
                    f"(this tool only ever writes into a directory it atomically created)")
    profile_bytes = Path(profile_path).read_bytes()
    prof = json.loads(profile_bytes)
    profile_sha = hashlib.sha256(profile_bytes).hexdigest()
    tool_sha = hashlib.sha256(Path(__file__).read_bytes()).hexdigest()
    vendor_sha = hashlib.sha256(VENDOR.read_bytes()).hexdigest()
    boot = read_immutable(boot_path)
    boot_sha = hashlib.sha256(boot).hexdigest()

    hdr = parse_android(boot, prof)
    kernel = boot[hdr["kernel_offset"]:hdr["kernel_offset"] + hdr["kernel_size"]]
    verify_image(kernel, prof)
    kern_sha = hashlib.sha256(kernel).hexdigest()

    symbols, base, ksmeta = recover_symbols(kernel, prof)
    cproof = prove_consumer(kernel, symbols, base, prof)

    bound = prof["replay"]["bound"]; roles = prof["symbols"]["roles"]
    i2c = prof["consumer_cfg"]["dt_amp_i2c"]
    intervals, payloads = [], {}
    for role, sym in roles.items():
        off = symbols[sym] - base
        if off < 0 or off + bound > len(kernel):
            die(f"{role} replay interval out of kernel bounds")
        for (a, b) in intervals:
            if not (off + bound <= a or off >= b):
                die(f"{role} interval overlaps another role")
        intervals.append((off, off + bound))
        blob = kernel[off:off + bound]
        gram = check_grammar(blob, prof)
        payloads[role] = {
            "symbol": sym, "symbol_virtual_address": hex(symbols[sym]),
            "kernel_file_offset": hex(off), "boot_a_file_offset": hex(off + hdr["kernel_offset"]),
            "replay_bytes": bound, "sha256": hashlib.sha256(blob).hexdigest(),
            "i2c_address": i2c[role], "firmware_name": f"tas5805m_dsp_{role}.bin",
            "grammar": gram, "_bytes": blob,
        }

    # canonical identity manifest: fully determined by inputs (no wall-clock, no mutable
    # strings as the only provenance). Re-running identical inputs yields identical bytes.
    manifest = {
        "scope": prof["scope"],
        "identity": {
            "profile_id": prof["profile_id"],
            "profile_sha256": profile_sha, "tool_sha256": tool_sha,
            "vendor_parser_sha256": vendor_sha, "tool_version": TOOL_VERSION,
            "capture_id": capture_id,
        },
        "source": {"boot_a_sha256": boot_sha, "kernel_sha256": kern_sha,
                   "android_header": hdr, "kernel_virtual_base": hex(base)},
        "kallsyms_independent_verification": ksmeta,
        "consumer_proof": cproof,
        "replay": prof["replay"],
        "bootstrap_match": {
            "kernel_sha256": kern_sha == prof["source"].get("bootstrap_kernel_sha256"),
            "boot_a_sha256": boot_sha == prof["source"].get("bootstrap_boot_a_sha256")},
        "roles": {r: {k: v for k, v in p.items() if k != "_bytes"} for r, p in payloads.items()},
    }
    gen = publish(out_dir, payloads, manifest)   # writes canonical manifest to disk first
    manifest = dict(manifest, _published_to=gen)  # runtime hint only; not in the written file
    return manifest


def publish(out_dir, payloads, manifest):
    """Atomic ALL-OR-NOTHING set publication. Build a COMPLETE generation directory in
    a hidden staging dir, fsync every file + the dir, then expose it with ONE directory
    rename into a fresh unique name, and point `current` at it with ONE symlink swap.
    No per-file renames into the public destination, so a reader/crash never sees a
    mixed generation.

    STATUS CONTRACT (what downstream provisioning must trust): the ONLY committed success
    signal is the `current` symlink resolving to a gen-* directory. A gen-* with NO
    `current` is an uncommitted orphan to be ignored (not a success). `audio-unavailable.json`
    with no `current` means fail-closed/unavailable. Consumers must never equate the mere
    existence of a gen-* directory with an approved successful attempt."""
    out_dir = Path(out_dir); out_dir.mkdir(parents=True, exist_ok=True)
    staging = Path(tempfile.mkdtemp(prefix=".gen-", dir=out_dir))
    published = None
    try:
        for role, p in payloads.items():
            fd = os.open(staging / p["firmware_name"], os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o444)
            with os.fdopen(fd, "wb") as f:
                f.write(p["_bytes"]); f.flush(); os.fsync(f.fileno())
        fd = os.open(staging / "amp-manifest.json", os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o444)
        with os.fdopen(fd, "w") as f:
            json.dump(manifest, f, indent=2); f.write("\n"); f.flush(); os.fsync(f.fileno())
        dfd = os.open(staging, os.O_RDONLY); os.fsync(dfd); os.close(dfd)
        # expose the complete generation under a fresh unique visible name (one rename)
        final = out_dir / ("gen-" + manifest["source"]["kernel_sha256"][:16] + "-" + staging.name[5:])
        os.replace(staging, final)       # staging was unique (mkdtemp) -> final is fresh
        published = final
        # single atomic pointer swap. Until `current` points at it, this generation is an
        # UNcommitted orphan — never observable — so if the swap itself fails we remove it
        # (removing a never-observable orphan is not "erasing a committed result").
        tmplink = out_dir / ".current.tmp"
        if tmplink.is_symlink() or tmplink.exists():
            tmplink.unlink()
        try:
            os.symlink(final.name, tmplink)
            os.replace(tmplink, out_dir / "current")   # COMMIT POINT: current now observable
        except OSError:
            for lo in final.glob("*"):
                try: lo.unlink()
                except OSError: pass
            try: final.rmdir()
            except OSError: pass
            published = None
            raise
        try:
            dfd = os.open(out_dir, os.O_RDONLY); os.fsync(dfd); os.close(dfd)
        except OSError:
            # current already points at a complete generation; a parent-dir fsync failure
            # here does not un-commit it and must NOT surface as a fail-closed result.
            pass
        return str(final)
    finally:
        if published is None and staging.exists():
            for lo in staging.glob("*"):
                lo.unlink()
            staging.rmdir()


def fail_closed(out_dir, reason):
    """Emit ONLY an audio-unavailable marker, and only into a directory this attempt owns
    that holds no committed generation. If `current` already exists the generation is
    committed/observable, so we add no contradictory marker (a committed result is not
    'no tables emitted'). Staging cleanup belongs to publish()'s own finally, never here
    (each attempt owns its directory exclusively, so there are no other in-flight stagings
    to touch)."""
    out_dir = Path(out_dir)
    if (out_dir / "current").is_symlink() or (out_dir / "current").exists():
        return
    out_dir.mkdir(parents=True, exist_ok=True)
    rec = {"status": "audio-unavailable", "reason": reason, "tool_version": TOOL_VERSION,
           "generated_utc": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
           "note": "No amp tables emitted. Mandatory provisioning should continue; audio stays inactive."}
    tmp = out_dir / ".audio-unavailable.json.tmp"
    tmp.write_text(json.dumps(rec, indent=2) + "\n")
    os.replace(tmp, out_dir / "audio-unavailable.json")


# =============================================================== self-test
def self_test():
    fx = HERE / "fixtures" / "verified-role-and-replay-profile.json"
    oracle = json.loads(fx.read_text())
    snap = Path("/fast-pool/home-ril3y/agent-mail/boot-diagnostic-20261205/evidence/boot_a-snapshot.img")
    if not snap.exists():
        print("SELF-TEST SKIP: fixture boot_a snapshot not present at", snap); return 0
    out = Path(tempfile.mkdtemp(prefix="amp-selftest-")) / "gen"   # must not pre-exist
    prof = HERE.parent.parent / "profiles" / "mirror-v1.1-tas5806.json"
    m = extract(str(snap), str(prof), str(out))
    want = {p["role"]: p["sha256"] for p in oracle["profiles"]}
    ok = True
    for role, sha in want.items():
        got = m["roles"][role]["sha256"]
        print(f"  {role:8s}: got {got[:16]} want {sha[:16]} {'OK' if got == sha else 'MISMATCH'}")
        ok &= got == sha
    print("  fingerprint:", m["consumer_proof"]["function_fingerprint_sha256"])
    print("  call_sites :", m["consumer_proof"]["call_sites"])
    print("  role_binding:", m["consumer_proof"]["role_binding"])
    print("SELF-TEST", "PASS" if ok else "FAIL", "(output in", out, ")")
    return 0 if ok else 1


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--boot-a"); ap.add_argument("--profile"); ap.add_argument("--out-dir")
    ap.add_argument("--capture-id"); ap.add_argument("--self-test", action="store_true")
    a = ap.parse_args()
    if a.self_test:
        return self_test()
    if not (a.boot_a and a.profile and a.out_dir):
        ap.error("--boot-a, --profile, --out-dir required (or --self-test)")
    try:
        m = extract(a.boot_a, a.profile, a.out_dir, a.capture_id)
    except Usage as e:
        print(f"USAGE ERROR (no output written): {e}", file=sys.stderr)
        return 4
    except Unsupported as e:
        fail_closed(a.out_dir, str(e))
        print(f"AUDIO-UNAVAILABLE (fail-closed): {e}", file=sys.stderr)
        return 2
    except Exception as e:  # infrastructure/unexpected: still no success-looking output
        fail_closed(a.out_dir, f"infrastructure error: {type(e).__name__}: {e}")
        print(f"INFRASTRUCTURE FAILURE (fail-closed): {type(e).__name__}: {e}", file=sys.stderr)
        return 3
    print(json.dumps(m["roles"], indent=2))
    print("OK: published generation", m["_published_to"])
    return 0


if __name__ == "__main__":
    sys.exit(main())
