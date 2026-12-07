# Wizard scripts

A wizard walks a person at the mirror through steps and records what the sensors
saw during each one. Each `.json` file here is one wizard. Nothing about a
particular test lives in the probe or the overlay: add a file, run it.

```sh
scripts/debug/mirror-debug.sh wizard services/lumenos-debug/wizards/swipe-basics.json
```

The mirror shows the instruction in large text with a countdown ("GET READY 3…",
then "GO"), marks each step ✓ or ✗ as it finishes, and shows DONE at the end. The
command blocks until the wizard finishes, then prints the per-step results and
saves the full result JSON on this host.

## Format

```json
{
  "id": "my-test",                 // letters, digits, - and _ ; names the result file
  "title": "Shown on the mirror",
  "about": "Free text for people reading the file.",
  "start": {                       // optional; this is the default
    "on": "raise-hand",            // sit and wait until a hand is raised and held still; "now" starts at once
    "say": "Raise your hand and hold it still to begin",
    "timeout": 180                 // give up (cancelled, nothing recorded) after this many seconds
  },
  "steps": [
    {
      "id": "left",                // unique within the wizard
      "say": "Raise, hold for READY, then swipe LEFT",   // the instruction, up to 160 characters
      "ready": 3,                  // seconds the instruction is shown before recording (default 3)
      "seconds": 6,                // seconds of recording (default 5)
      "signals": ["left"],         // optional: the hand signals that must fire, in order; [] means none may fire
      "checks": [                  // optional: numeric expectations over the recorded frames
        {"metric": "changedPct", "stat": "max", "op": ">=", "value": 3, "label": "movement seen"}
      ],
      "snapshot": "full"           // optional: "preview" (90x160 gray, stored in the result) or
                                   // "full" (one upright full-resolution PNG saved beside the result)
    }
  ]
}
```

A step with neither `signals` nor `checks` is capture-only and gets no verdict.

**Metrics** (one value per analysed frame): `changedPct`, `meanAbs`, `luma`, `cells`
(changed cells), `feederScore` (the live presence feeder's own score, when it runs),
`tipX`, `tipY` (tracked point, 0..1), `brightness` (measured backlight),
`presenceAge`, `palm` (1 or 0 on the frame a held hand was judged open palm or not; absent
otherwise) and `palmFingers`. The special metric `armed` is the number of times the raise-and-hold
gate armed during the step.

**stat**: `min` `max` `median` `mean` `last` `count`. **op**: `>=` `<=` `>` `<` `==`.

## Results

On the mirror: `~/lumenos/debug/wizard/results/<id>-<time>.json`, plus any `full`
snapshots as PNG. Each step records its verdict, the checks with the values they
got, the signals with timestamps, a per-metric summary and every sample. `full`
snapshots are images of whoever is at the mirror: treat them accordingly.
