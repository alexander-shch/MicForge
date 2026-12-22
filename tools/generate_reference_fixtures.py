"""Generate deterministic synthetic reference-match fixtures (24 kHz mono PCM)."""
from pathlib import Path
import array, hashlib, json, math, random, wave

root = Path(__file__).resolve().parents[1] / "Tests" / "fixtures" / "reference"
root.mkdir(parents=True, exist_ok=True)
sr = 24000
manifest = {}
for case in ("clean", "game_bed", "compressed", "sibilant"):
    rng = random.Random(351 + len(case))
    source, target = [], []
    for i in range(sr * 3):
        t = i / sr
        env = max(0, min(1, (math.sin(2*math.pi*1.35*t) + .55) * 2))
        env *= .65 + .35 * math.sin(2*math.pi*3.1*t)**2
        voice = sum(math.sin(2*math.pi*145*h*t + h*.37) / h for h in range(1, 13))
        hiss = rng.uniform(-1, 1) - rng.uniform(-1, 1)
        x = .18 * env * voice + .001 * hiss
        y = .17 * env * (voice + .35*math.sin(2*math.pi*870*t))
        if case == "game_bed":
            y += .075 * rng.uniform(-1,1) + .035*math.sin(2*math.pi*63*t)
        elif case == "compressed":
            y = .22 * math.tanh(5 * y)
            x *= .65 + .35 * math.sin(2*math.pi*.7*t)**2
        elif case == "sibilant":
            x += .12 * hiss * (math.sin(2*math.pi*2.7*t)**8)
            y += .015 * hiss
        source.append(round(max(-.98,min(.98,x))*32767))
        target.append(round(max(-.98,min(.98,y))*32767))
    for label, samples in (("source", source), ("reference", target)):
        name = f"{case}_{label}.wav"
        with wave.open(str(root/name), "wb") as w:
            w.setparams((1,2,sr,0,"NONE","not compressed"))
            w.writeframes(array.array("h", samples).tobytes())
        manifest[name] = hashlib.sha256((root/name).read_bytes()).hexdigest()
(root/"sha256.json").write_text(json.dumps(manifest, indent=2)+"\n")
