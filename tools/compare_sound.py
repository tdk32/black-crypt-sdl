"""Vergleicht den Klang des Ports mit dem Original in WinUAE: Musik des Intros und die Geraeusche im Dungeon.

Aufruf: python tools/compare_sound.py record   (etwa 5 Minuten; nichts ist zu hoeren)
        python tools/compare_sound.py monsters [karte ...]  (Klaenge der Monster, bis zu fuenf Karten gleichzeitig in 3 Minuten)
        python tools/compare_sound.py compare  (rechnet den Port mit bc_sound_dump und vergleicht alles Aufgenommene)
Aufnahmen und Ergebnisse liegen in re/captures/klang. Die Geraeusche loest das Skript im laufenden Original aus, indem es die
Auftraege des Spiels (S1+0x1EF80) selbst eintraegt; gespielt werden sie vom Original.
"""
import json
import os
import re
import struct
import subprocess
import sys
import time
from concurrent.futures import ProcessPoolExecutor

import numpy as np
from scipy.signal import fftconvolve, lfilter

from compare_game import CODE, Game, saves_at
from winuae import EXE, ROOT, SLOT, Amiga

OUT, RATE = ROOT / "re" / "captures" / "klang", 48000
FILMS = OUT / f"platz{SLOT}" if SLOT else OUT  # hierhin nimmt WinUAE auf
SOUNDS, MONSTERS, STEPS, CRIES = 0x26C9A, 0x26D44, 0x26DAE, 0x26E56  # Tabellen in S1, siehe src/core/mixer.cpp
SILENT = ("sound_frequency=48000\nsound_channels=stereo\nsound_stereo_separation=10\nsound_stereo_mixing_delay=0\n"
          "sound_interpol=anti\nsound_filter=off\nsound_filter_type=enhanced\nsound_volume=100\nfloppy0sound=0\nfloppy1sound=0\n")


def word(at): return int.from_bytes(CODE[at:at + 2], "big")


def entry(kind, number):
    """Tabelleneintrag eines Klangs: Stelle in S1 oder None. Art wie in bc_sound_dump."""
    if kind == 0:
        return SOUNDS + 6 * number
    for at in range(MONSTERS, STEPS, 4):
        if word(at) == number:
            found = (STEPS if kind == 1 else CRIES) + 6 * word(at + 2)
            return found if word(found) else None


def prepare(video=False):
    """WinUAE nimmt den Ton als AVI ohne Bild auf und gibt dabei nichts aus. Braucht ein Tonformat in der winuae.ini.

    Als Quelle nimmt es ohne Einstellungsfenster immer 44100 Hz mono an. Mit demselben Ziel rechnet es nichts um, und die Werte
    kommen unveraendert an: in Wahrheit 48000 Hz, links und rechts abwechselnd.
    Mit video kommt jedes Bild unkomprimiert dazu; der Ton wird dann auf die Bilddauer gestreckt und taugt nicht zum Vergleich."""
    FILMS.mkdir(parents=True, exist_ok=True)
    path = EXE / "winuae.ini"
    text = path.read_bytes().decode("utf-8-sig")
    text = re.sub(r"\[AVConfiguration\][^\[]*", "", text).rstrip()
    text = re.sub(r"VideoPath=[^\r\n]*", lambda _: f"VideoPath={FILMS}\\", text)
    pcm = struct.pack("<HHIIHHH", 1, 1, 44100, 88200, 2, 16, 0).hex().upper()
    text += f"\r\n\r\n[AVConfiguration]\r\nFrameLimiter=1\r\nNoSoundOutput=1\r\nNoSoundSync=1\r\nAudioConfigurationVars={pcm}\r\n"
    if video:  # COMPVARS mit fccType vidc und fccHandler "DIB " (unkomprimiert)
        vars = struct.pack("<iIQ4s4sQQQQiiiiiiQii", 96, 1, 0, b"vidc", b"DIB ", 0, 0, 0, 0, 0, 0, 0, 10000, 0, 0, 0, 0, 0).hex().upper()
        text += f"VideoConfigurationVars={vars}\r\nVideoConfigurationState=00\r\n"
    path.write_bytes(b"\xef\xbb\xbf" + text.encode())


def start(amiga):
    """Tonaufnahme anfangen, bevor WinUAE ueberhaupt Ton ausgibt. Liefert die Datei."""
    time.sleep(2)
    before = set(FILMS.glob("output_*.avi"))
    amiga.event("SPC_VIDEORECORD", 1), time.sleep(0.5)
    amiga.send("CFG sound_output exact"), time.sleep(2)
    path, = set(FILMS.glob("output_*.avi")) - before
    return path


class Listener(Game):
    """Das Original mit Tonaufnahme vom Einschalten an."""
    def skip_intro(self):
        self.recording, self.log = start(self), []
        super().skip_intro()

    def seconds(self): return self.recording.stat().st_size / (4 * RATE)  # ungefaehr

    def filter(self, mode): self.send(f"CFG sound_filter {mode}"), time.sleep(1), self.log.append((self.seconds(), mode))

    def play(self, orders, wait):
        """orders: (Art, Nummer, Lautstaerke, Kanal), alle im selben Bild."""
        states, entries, volumes = [0xFF] * 4, [0] * 4, [0] * 4
        for kind, number, volume, channel in orders:
            states[channel], entries[channel], volumes[channel] = 2, self.code + entry(kind, number), volume
        block = struct.pack(">4B4I4H", *states, *entries, *volumes)
        self.log.append((self.seconds(), orders))
        self.send(f"DBG W {self.code + 0x1EF80:x} " + " ".join(f"{v:04x}.w" for v in struct.unpack(">14H", block)))
        time.sleep(wait)


def record_intro(seconds=65):
    with Amiga(extra=SILENT) as amiga:
        path = start(amiga)
        time.sleep(18 + seconds)
        led = amiga.memory(0xBFE001, 1)[0] >> 1 & 1
        amiga.event("SPC_VIDEORECORD", 0), time.sleep(1)
    (OUT / "intro.json").write_text(json.dumps({"datei": path.name, "led": led}))


def record_game():
    with Listener("A", extra=SILENT) as game:
        assert game.memory(game.code + SOUNDS, 84) == CODE[SOUNDS:SOUNDS + 84]
        card, models = game.variable(0x1E5C), struct.unpack(">3H", game.memory(game.code + 0x2223E, 6))  # die drei Arten der Karte
        assert any(models), "Das Spiel ist nicht im Dungeon"
        kinds = [(0, n) for n in range(14)] + [(k, n) for n in models for k in (1, 2) if n and entry(k, n)]
        game.log.append((game.seconds(), "off"))
        for i, (kind, number) in enumerate(kinds):
            game.play([(kind, number, 64, i % 4)], 2.4)
        for volume in (32, 9):
            game.play([(0, 7, volume, 0), (0, 7, 64, 1)], 1.5)  # links leiser als rechts
        game.play([(0, 2, 64, 0), (0, 2, 64, 1), (0, 0, 64, 2), (0, 0, 64, 3)], 2.5)
        for _ in range(3):  # ein Geraeusch unterbricht das andere
            game.play([(0, 0, 64, 0)], 0.35), game.play([(0, 1, 64, 0)], 2)
        game.filter("emulated")
        for i, (kind, number) in enumerate(kinds[:8]):
            game.play([(kind, number, 64, i % 4)], 2.4)
        led = game.memory(0xBFE001, 1)[0] >> 1 & 1
        game.event("SPC_VIDEORECORD", 0), time.sleep(1)
        (OUT / "aufnahme.json").write_text(json.dumps({"datei": game.recording.name, "karte": card, "led": led, "log": game.log}))
        print(f"Karte {card}, {len(kinds)} Klaenge, {game.recording.name} {game.seconds():.0f} s")


# Je Karte ein Ort, an dem der Port speichert und das Original laedt
PLACES = {2: "54,8,2", 3: "37,22,3", 4: "19,31,0", 5: "12,13,1", 6: "28,25,3", 7: "11,34,1", 8: "4,12,2", 9: "22,25,0", 10: "8,6,3",
          11: "28,26,3", 12: "4,11,2", 13: "11,10,0"}


class Visitor(Listener):
    """Wie Listener, die Aufnahme beginnt aber erst im Dungeon, und dort steht die Zeit still: Sonst erschlagen die Monster die Gruppe."""
    def skip_intro(self): Game.skip_intro(self)

    def find(self):  # noch vor dem Klick, der das Spiel beginnt
        super().find()
        assert self.memory(self.code + 0x8B2, 4) == CODE[0x8B2:0x8B6]
        self.send(f"DBG W {self.code + 0x8B2:x} 4e75.w"), time.sleep(0.2)  # Spieltakt: gleich zurueck (rts), nur im Speicher
        assert self.memory(self.code + 0x8B2, 2) == b"\x4e\x75"

    def listen(self): self.recording, self.log = start(self), []


def record_monsters(cards):
    prepare()
    for card in cards:
        _, disk = saves_at("A", f"{card},{PLACES[card]}")
        with Visitor("A", extra=SILENT, save_disk=disk) as game:
            assert game.variable(0x1E5C) == card
            models = struct.unpack(">3H", game.memory(game.code + 0x2223E, 6))
            kinds = [(k, n) for n in models for k in (1, 2) if n and entry(k, n)]
            clock = game.variable(0x1750)
            game.listen()
            game.log.append((game.seconds(), "off"))
            for i, (kind, number) in enumerate(kinds * 2):  # zweimal, je Seite einmal, wenn die Anzahl ungerade ist
                game.play([(kind, number, 64, 2 + i % 2)], 2.4)
            assert game.variable(0x1750) == clock, "Der Spieltakt lief weiter"
            game.event("SPC_VIDEORECORD", 0), time.sleep(1)
            (OUT / f"monster_{card:02}.json").write_text(json.dumps({"datei": game.recording.relative_to(OUT).as_posix(), "karte": card, "led": 0, "log": game.log}))
            print(f"Karte {card}: {kinds}", flush=True)
        time.sleep(2)


def record():
    prepare(), record_intro(), time.sleep(1), record_game()


def recorded(path):
    """Tonspur der AVI-Datei (Zahlen je Zeitpunkt, links und rechts)."""
    data, blocks = path.read_bytes(), []
    at = data.find(b"00wb")  # der Kopf fehlt, wenn WinUAE die Datei nicht geschlossen hat
    while at + 8 <= len(data):
        name, size = data[at:at + 4], int.from_bytes(data[at + 4:at + 8], "little")
        if name in (b"LIST", b"RIFF"):
            at += 12
            continue
        if name[2:] == b"wb":
            blocks.append(data[at + 8:at + 8 + size])
        at += 8 + size + (size & 1)
    data = b"".join(blocks)
    return np.frombuffer(data[:len(data) // 4 * 4], "<i2").reshape(-1, 2) / 32768


def port(seconds, *what):
    path = OUT / f"port_{os.getpid()}.f32"  # mehrere Auswertungen nebeneinander
    subprocess.run([ROOT / "build" / "release" / "bc_sound_dump.exe", ROOT / "original" / "amiga", path, str(seconds), *map(str, what)], check=True)
    sound = np.fromfile(path, "<f4").reshape(-1, 2).astype(float)
    path.unlink()
    return sound


def port_filter(x):
    """Dieselben Tiefpaesse wie Paula::render, fuer die ungefilterte Aufnahme."""
    keep = 1 - np.exp(-2 * np.pi * 4421 / RATE)
    turn = 2 * np.pi * 3091 / RATE
    alpha = np.sin(turn) / (2 * 0.66)
    x = lfilter([keep], [1, keep - 1], x, axis=0)
    return lfilter((1 - np.cos(turn)) / 2 * np.array([1, 2, 1]), [1 + alpha, -2 * np.cos(turn), 1 - alpha], x, axis=0)


def find(sound, piece):
    """Stelle in sound, an der piece am besten passt."""
    a = sum(fftconvolve(sound[:, c], piece[::-1, c], "valid") for c in range(piece.shape[1]))
    power = np.concatenate([[0], np.cumsum((sound ** 2).sum(1))])
    power = power[len(piece):] - power[:-len(piece)]
    return int(np.argmax(a / np.sqrt(np.maximum(power, 1e-6 * power.max() + 1e-12))))


def fit(theirs, ours):
    """Restversatz in Abtastwerten, Verstaerkung und Rest in dB: theirs = Verstaerkung * ours + Rest."""
    n = len(ours)
    window = np.hanning(n)[:, None]
    a, b = np.fft.rfft(theirs * window, axis=0), np.fft.rfft(ours * window, axis=0)
    f = np.fft.rfftfreq(n)
    cross = (a * b.conj()).sum(1)
    shifts = np.arange(-3, 3, 0.02)
    shift = shifts[np.argmax([(cross * np.exp(2j * np.pi * f * s)).real.sum() for s in shifts])]
    b = b * np.exp(-2j * np.pi * f * shift)[:, None]
    gain = (a * b.conj()).real.sum() / max((abs(b) ** 2).sum(), 1e-12)
    rest = (abs(a - gain * b) ** 2).sum() / max((abs(a) ** 2).sum(), 1e-12)
    return shift, gain, 10 * np.log10(max(rest, 1e-12))


def near(sound, at, piece, margin=600):
    """Dieselbe Stelle in der Aufnahme fein suchen: Versatz in Abtastwerten, Pegel, Rest in dB."""
    lag = find(sound[at - margin:at + len(piece) + margin], piece) - margin
    shift, gain, rest = fit(sound[at + lag:at + lag + len(piece)], piece)
    return lag + shift, gain, rest


def lags(job):
    """near() fuer alle Stuecke zu 50 ms eines Abschnitts auf einer Seite."""
    _, _, sound, start, ours = job
    piece = RATE // 20
    pieces = [(start + at, ours[at:at + piece]) for at in range(0, len(ours) - piece, piece)]
    return [near(sound, there, mine, 960) for there, mine in pieces
            if (mine ** 2).mean() > 1e-6 and there >= 960 and there + piece + 960 <= len(sound)]


def report(sound, ours, pairs):
    """pairs: (Name, Stelle in der Aufnahme, Stelle im Port, Laenge). In Stuecken zu 50 ms vergleichen, beide Seiten getrennt."""
    jobs = [(name, side, sound[max(there - 960, 0):there + length + 960, side:side + 1], min(there, 960), ours[here:here + length, side:side + 1])
            for name, there, here, length in pairs for side in range(2)]
    with ProcessPoolExecutor(6) as pool:  # nicht alle Kerne: nebenher kann WinUAE in Echtzeit mitschneiden
        for (name, side, *_), found in zip(jobs, pool.map(lags, jobs)):
            if found:
                lag, gain, rest = np.array(found).T
                print(f"  {'rechts' if side else 'links '} {name}: Versatz {np.median(lag) / 48:5.2f} ms ({np.percentile(lag, 5) / 48:.2f} bis "
                      f"{np.percentile(lag, 95) / 48:.2f}), Pegel {np.median(gain):.4f}, Rest {np.median(rest):.1f} dB, bestes Viertel {np.percentile(rest, 25):.1f} dB")


def compare_intro():
    info = json.loads((OUT / "intro.json").read_text())
    sound = port_filter(recorded(OUT / info["datei"]))
    ours = port(60, "intro")
    begin = find(sound[:60 * RATE], ours[:6 * RATE])
    length = min(60, (len(sound) - begin) // RATE - 1)
    print(f"Intro: Musik ab {begin / RATE:.2f} s der Aufnahme, LED-Filter {'aus' if info['led'] else 'an'}")
    report(sound, ours, [(f"{s:3} s", begin + s * RATE, s * RATE, 10 * RATE) for s in range(0, length - 9, 10)])


def compare_show(name, film, clicks=()):
    """Musik einer ganzen Folge (intro, abspann) mit einer Tonaufnahme, jedes Stueck fuer sich und das Leiserwerden am Ende."""
    sound, path = port_filter(recorded(OUT / film)), OUT / f"{name}.f32"
    text = subprocess.run([ROOT / "build" / "release" / "bc_sound_dump.exe", ROOT / "original" / "amiga", path, "420", "bilder", name, *map(str, clicks)],
                          check=True, capture_output=True, text=True).stdout
    ours = np.fromfile(path, "<f4").reshape(-1, 2).astype(float)
    begins = [int(line.split()[-1]) * RATE // 50 for line in text.splitlines() if line.startswith("Musik")]
    fades = [int(line.split()[-1]) * RATE // 50 for line in text.splitlines() if line.startswith("leiser")]
    print(f"{name}: {len(begins)} Stuecke, leiser bei {[round(f / RATE, 1) for f in fades]} s im Port")
    at = 0
    for n, here in enumerate(begins):
        end = min([f for f in fades if f > here] + begins[n + 1:n + 2] + [len(ours)])
        # nicht zu weit suchen: Die Stuecke wiederholen sich
        there = at + find(sound[at:at + (40 if n == 0 else 260) * RATE], ours[here:here + 5 * RATE])
        print(f" Stueck {n + 1}: ab {there / RATE:.2f} s der Aufnahme, {(end - here) / RATE:.0f} s im Port")
        report(sound, ours, [(f"{s:3} s", there + s * RATE, here + s * RATE, min(20 * RATE, end - here - s * RATE)) for s in range(0, (end - here) // RATE - 1, 20)])
        at = there + 5 * RATE


def compare_game(name="aufnahme.json"):
    info = json.loads((OUT / name).read_text())
    raw = recorded(OUT / info["datei"])
    sound, mode, log = port_filter(raw), None, info["log"]
    print(f"Geraeusche auf Karte {info['karte']}, LED-Filter {'aus' if info['led'] else 'an'}")
    for i, (at, orders) in enumerate(log):
        if isinstance(orders, str):
            mode = orders
        if isinstance(orders, str) or mode != "off":
            continue
        ours = port(2.4, info["karte"], *(f"0,{k},{n},{v},{c}" for k, n, v, c in orders))
        loud = np.flatnonzero(abs(ours).max(1) > 1e-4)
        ours = ours[:min(loud[-1] + 480, len(ours))]
        around = sound[max(int((at - 1.5) * RATE), 0):int((at + 4) * RATE)]
        if i + 1 < len(log) and log[i + 1][0] - at < 1:
            continue  # wird gleich unterbrochen
        lag = find(around, ours)
        there = around[lag:lag + len(ours)]
        # Was auf den anderen Kanaelen vom Intro stehen geblieben ist, gehoert nicht dazu: der Gleichanteil faellt weg
        shift, gain, rest = fit(there - there.mean(0), ours - ours.mean(0))
        print(f"  {str(orders):52} Pegel {gain:.4f}, Rest {rest:6.1f} dB")


def compare():
    compare_intro(), compare_game()
    for path in sorted(OUT.glob("monster_*.json")):
        compare_game(path.name)


if __name__ == "__main__":
    if sys.argv[1] == "monsters":
        cards = [int(card) for card in sys.argv[2:]] or list(PLACES)
        if SLOT or len(cards) == 1:
            record_monsters(cards)
        else:  # bis zu fuenf Amigas nebeneinander, jeder mit seinen Karten
            jobs = [subprocess.Popen([sys.executable, __file__, "monsters", *map(str, cards[n::5])], env=os.environ | {"BC_SLOT": str(n + 1)} if n else None)
                    for n in range(min(5, len(cards)))]
            sys.exit(max(job.wait() for job in jobs))
    else:
        {"record": record, "compare": compare}[sys.argv[1]]()
