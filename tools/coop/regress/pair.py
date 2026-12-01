#!/usr/bin/env python3
"""Co-op regression runs (tools/coop/regress/README.md): two coopsim clients, seats 0 and 1, in one room of a real co-op
server, with the poll played between them. Each scenario starts both clients from saved states, makes one player do
something the game would do, syncs, and checks the other player's game.

  pair.py --lab DIR --server URL [--out DIR] [scenario ...]      (or SMZ3_COOP_SERVER=URL)

DIR holds the ROM (base.sfc) and the .state files; they come from the user's own game and stay out of the repository.
"""
import argparse
from collections import deque
import json
import os
import subprocess
import sys
import time
import urllib.error
import urllib.request
import uuid

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..', '..'))
SAVE = 0xF000          # $7EF000: the ALttP save block in work RAM


class Sim:
    """One coopsim process; every command returns the lines it printed before OK."""

    def __init__(self, exe, lab, name, rom=None):
        env = dict(os.environ, SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy')
        self.p = subprocess.Popen([exe, rom or os.path.join(lab, 'base.sfc')], cwd=lab, env=env, text=True,
                                  stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        self.name, self.notices = name, []
        self.p.stdout.readline()   # READY

    def cmd(self, line):
        self.p.stdin.write(line + '\n')
        self.p.stdin.flush()
        out = []
        while True:
            l = self.p.stdout.readline()
            if not l:
                raise RuntimeError(self.name + ' stopped at: ' + line[:60])
            l = l.rstrip('\n')
            if l == 'OK':
                return out
            if l.startswith('NOTICE '):
                self.notices.append(l[7:])
            out.append(l)

    def run(self, frames):
        self.cmd('run %d' % frames)

    def state(self, name):
        for l in self.cmd('state ' + name):
            if l.startswith('ERROR'):
                raise RuntimeError(l)

    def peek(self, addr, n=1):
        for l in self.cmd('peek %X %X' % (addr, n)):
            if l.startswith('PEEK'):
                return [int(b, 16) for b in l.split()[2:]]
        return []

    def peek16(self, addr):
        b = self.peek(addr, 2)
        return b[0] | b[1] << 8

    def poke(self, addr, v):
        self.cmd('poke %X %X' % (addr, v & 0xFF))

    def poke16(self, addr, v):
        self.cmd('poke16 %X %X' % (addr, v & 0xFFFF))

    def coop(self):
        for l in self.cmd('coop'):
            if l.startswith('COOP'):
                return l
        return ''

    def shot(self, path):
        self.cmd('shot ' + path)

    def close(self):
        try:
            self.cmd('quit')
        except Exception:
            pass
        self.p.wait(timeout=10)


class Room:
    """A room on the server and the poll for each seat."""

    def __init__(self, server, sims):
        self.server, self.sims, self.tokens, self.since = server, sims, [], []
        self.installs = [str(uuid.uuid4()) for _ in range(4)]   # one device a seat: joining again gives the seat back

    def post(self, what, body):
        req = urllib.request.Request(self.server + '/api/coop/' + what, data=json.dumps(body).encode(),
                                     headers={'Content-Type': 'application/json'})
        try:
            with urllib.request.urlopen(req, timeout=15) as r:
                return json.loads(r.read().decode())
        except urllib.error.HTTPError as e:
            if e.code == 429:   # every refused try counts too, so waiting and trying again only makes it longer
                raise RuntimeError('the server makes 30 rooms an hour for one address; restart a staging server to clear it')
            raise

    def player(self, i):
        return {'install': self.installs[i], 'player': 'Reg' + 'ABCD'[i], 'country': '', 'version': '', 'game': 'z3'}

    def open(self, join=None, **options):
        a = self.post('create', dict(self.player(0), public=False))
        self.code, self.tokens, self.since = a['code'], [a['token']], [0]
        self.sims[0].cmd('seat 0')
        for i in range(1, len(self.sims) if join is None else join):
            self.join(i)
        self.post('start', dict(options, token=self.tokens[0]))

    def join(self, i):
        b = self.post('join', dict(self.player(i), code=self.code))
        if i < len(self.tokens):
            self.tokens[i], self.since[i] = b['token'], 0
        else:
            self.tokens.append(b['token'])
            self.since.append(0)
        self.sims[i].cmd('seat %d' % i)

    def restart(self, i, state, exe, lab):
        """Seat i's game is closed and started again from state, and comes back into the room as the same device."""
        self.sims[i].close()
        self.sims[i] = Sim(exe, lab, self.sims[i].name)
        self.sims[i].state(state)
        self.join(i)
        return self.sims[i]

    def sync_some(self, seats, rounds=2, frames=40):
        """As sync, for some seats only: the others are away (no polls, their games stopped)."""
        for _ in range(rounds):
            for i in seats:
                self.poll(i)
            for i in seats:
                self.sims[i].run(frames)

    def poll(self, i):
        fields = None
        for l in self.sims[i].cmd('fields'):
            if l.startswith('FIELDS '):
                fields = json.loads(l[7:])
        ans = self.post('poll', dict(fields, token=self.tokens[i], since=self.since[i]))
        self.since[i] = max([self.since[i]] + [e.get('seq', 0) for e in ans.get('log', [])])
        self.sims[i].cmd('answer ' + json.dumps(ans, separators=(',', ':')))
        return ans

    def sync(self, rounds=2, frames=40):
        """Every seat polls, the games run, again: an event reaches the others within one round."""
        for _ in range(rounds):
            for i in range(len(self.tokens)):
                self.poll(i)
            for s in self.sims[:len(self.tokens)]:
                s.run(frames)


class Check:
    def __init__(self):
        self.results = []

    def __call__(self, scenario, what, ok, detail=''):
        self.results.append((scenario, what, bool(ok), detail))
        print('  %s  %s%s' % ('PASS' if ok else 'FAIL', what, ('  (' + detail + ')') if detail and not ok else ''))


def room_word(sim, room):
    return sim.peek16(SAVE + room * 2)


def keys(sim, d):
    return sim.peek(SAVE + 0x37C + d)[0]


def set_keys(sim, d, k):
    sim.poke(SAVE + 0x37C + d, k)
    sim.poke(SAVE + 0x36F, k)


# ---- scenarios: each gets (room, A, B, check, out) with both clients seated ----

def sc_chest_same_room(room, a, b, check, out):
    """A opens a chest in the room B stands in: it opens in front of B (live $0402)."""
    a.state('sw58.state'); b.state('sw58.state')
    room.sync()
    b.shot(out + '/chest_b_before.bmp')
    a.poke16(0x402, a.peek16(0x402) | 0x200)   # Skull Woods 0x58: the Map Chest (save bit 0x20 is $0402 bit 0x200)
    a.run(40)
    room.sync(rounds=3, frames=60)
    b.shot(out + '/chest_b_after.bmp')
    check('chest_same_room', "B's live chest bits have the Map Chest", b.peek16(0x402) & 0x200, '$0402=%04X' % b.peek16(0x402))


def sc_door_same_room(room, a, b, check, out):
    """A opens a key door in B's room spending a key: it opens in front of B and the key count is the room's for both."""
    a.state('sw58.state'); b.state('sw58.state')
    d = 0x10 // 2   # Skull Woods: room 0x58's door 1 (type 1C, small key) is bit 0x4000
    set_keys(a, d, 1); set_keys(b, d, 1)
    room.sync()
    b.shot(out + '/door_b_before.bmp')
    a.poke16(0x400, a.peek16(0x400) | 0x4000)
    set_keys(a, d, 0)
    a.run(40)
    room.sync(rounds=3, frames=60)
    b.shot(out + '/door_b_after.bmp')
    check('door_same_room', "B's key door is open", b.peek16(0x400) & 0x4000 and b.peek16(0x68C) & 0x4000,
          '$0400=%04X $068C=%04X' % (b.peek16(0x400), b.peek16(0x68C)))
    check('door_same_room', 'both have the same key count', keys(a, d) == keys(b, d), 'A %d B %d' % (keys(a, d), keys(b, d)))


def live_door(room, a, b, check, out, scenario, what, state, bit, frames=60, drawn=True):
    """A opens door bit of the room both stand in: B's game opens it with its own routine."""
    a.state(state); b.state(state)
    room.sync()
    b.shot(out + '/%s_before.bmp' % scenario)
    a.poke16(0x400, a.peek16(0x400) | bit)
    a.run(40)
    room.sync(rounds=3, frames=frames)
    b.run(frames)
    b.shot(out + '/%s_after.bmp' % scenario)
    ok = b.peek16(0x400) & bit and (not drawn or b.peek16(0x68C) & bit)
    check(scenario, what, ok, '$0400=%04X $068C=%04X' % (b.peek16(0x400), b.peek16(0x68C)))


def sc_bomb_wall(room, a, b, check, out):
    """A bombs a wall of B's room: it opens in front of B (Skull Woods 0x58 door 3, 0x57 door 0; type 2E)."""
    live_door(room, a, b, check, out, 'bomb_wall', "B's bomb wall in room 0x58 opens", 'sw58.state', 0x1000)
    live_door(room, a, b, check, out, 'bomb_wall', "B's bomb wall in room 0x57 opens", 's57.state', 0x8000)


def sc_blast_wall(room, a, b, check, out):
    """A blows up the big blast wall of B's room (Skull Woods 0x58 door 0, type 30): it blows up in front of B."""
    live_door(room, a, b, check, out, 'blast_wall', "B's blast wall goes", 'sw58.state', 0x8000, frames=200, drawn=False)


def sc_shutter_notice(room, a, b, check, out):
    """A opens a shutter of B's room (room 0x59 door 2, type 40), which no routine opens live: B is told to re-enter."""
    a.state('r59.state'); b.state('r59.state')
    room.sync()
    n = len(b.notices)
    a.poke16(0x400, a.peek16(0x400) | 0x2000)
    a.run(40)
    room.sync(rounds=3, frames=60)
    check('shutter_notice', 'B is told to re-enter', any('re-enter' in t for t in b.notices[n:]), '; '.join(b.notices[n:]))
    m = len(b.notices)
    room.sync(rounds=2, frames=60)
    check('shutter_notice', 'only once', len(b.notices) == m, '; '.join(b.notices[m:]))


def sc_room_event_notice(room, a, b, check, out):
    """A sets off an event of B's room from elsewhere (a save bit past its chests that is no location's): B is told."""
    a.state('house2.state'); b.state('r59.state')
    room.sync()
    chests = ((1 << (b.peek(0x498)[0] // 2)) - 1) << 4
    have = room_word(a, 0x59) | room_word(b, 0x59) | b.peek16(0x402) >> 4
    bit = next((m for m in (0x0800, 0x0200, 0x0100, 0x0080) if not (have | chests | 0x0010) & m), 0)
    n = len(b.notices)
    a.poke16(SAVE + 0x59 * 2, room_word(a, 0x59) | bit)
    a.run(40)
    room.sync(rounds=3, frames=60)
    check('room_event_notice', 'B is told of bit %04X' % bit, bit and any('re-enter' in t for t in b.notices[n:]),
          '; '.join(b.notices[n:]))


def sc_area_notice(room, a, b, check, out):
    """A lifts the castle's Agahnim barrier (area 0x1B bit 0x40), which has no live drawing: B there is told."""
    a.state('house2.state'); b.state('ow1b.state')
    room.sync()
    if (a.peek(SAVE + 0x29B)[0] | b.peek(SAVE + 0x29B)[0]) & 0x40:
        check('area_notice', 'B is told', False, 'the barrier is gone already in the state')
        return
    n = len(b.notices)
    a.poke(SAVE + 0x29B, a.peek(SAVE + 0x29B)[0] | 0x40)
    a.run(40)
    room.sync(rounds=3, frames=60)
    check('area_notice', 'B is told', any('re-enter' in t for t in b.notices[n:]), '; '.join(b.notices[n:]))


def sc_bombed_entrance(room, a, b, check, out):
    """A bombs open an entrance in the area B stands in: B's screen shows it (the map16 tilemap changes). Only areas with
    a bombable entrance (kSecondaryOverlayPerOw, $02:EB29, not 0)."""
    for st, area, name in (('ow18.state', 0x18, 'Kakariko'), ('ow34.state', 0x34, 'area 0x34'), ('ow35b.state', 0x35, 'Lake Hylia')):
        a.state('house2.state'); b.state(st)
        room.sync()
        o = SAVE + 0x280 + area
        if b.peek(0x8A)[0] != area:
            check('bombed_entrance', name, False, '%s is in area %02X' % (st, b.peek(0x8A)[0]))
            continue
        if (a.peek(o)[0] | b.peek(o)[0]) & 0x02:
            check('bombed_entrance', name, False, 'already open in the state')
            continue
        before = b.peek(0x2000, 0x2000)
        a.poke(o, a.peek(o)[0] | 0x02)
        a.run(40)
        room.sync(rounds=3, frames=80)
        b.run(60)
        b.shot(out + '/bombed_%02X.bmp' % area)
        changed = sum(x != y for x, y in zip(before, b.peek(0x2000, 0x2000)))
        check('bombed_entrance', '%s: B has the bit and its tilemap changed' % name, b.peek(o)[0] & 0x02 and changed,
              'bit %02X, %d bytes changed' % (b.peek(o)[0], changed))


def floor_sprites(sim, kind):
    st, ty = sim.peek(0xDD0, 16), sim.peek(0xE20, 16)
    return sum(1 for k in range(16) if st[k] and ty[k] == kind)


def sc_floor_item(room, a, b, check, out):
    """A picks up the item lying in Tower of Hera's Basement Cage (room 0x87) while B stands there: it goes away in B's
    room and nothing waits. In the lab's seed it is a small key, which only the key count carries."""
    a.state('r87.state'); b.state('r87.state')
    room.sync()
    lying = floor_sprites(b, 0xEB)
    b.shot(out + '/floor_b_before.bmp')
    a.poke16(0x402, a.peek16(0x402) | 0x4000)   # loc 298: o=0x10F bit 0x04, save bit 0x0400, $0402 bit 0x4000
    a.run(40)
    room.sync(rounds=4, frames=80)
    b.run(120)
    b.shot(out + '/floor_b_after.bmp')
    check('floor_item', 'the item lay in B\'s room first', lying, str(lying))
    check('floor_item', "it is gone from B's room", floor_sprites(b, 0xEB) == 0, str(floor_sprites(b, 0xEB)))
    check('floor_item', "B's room has it taken", b.peek16(0x402) & 0x4000, '$0402=%04X' % b.peek16(0x402))
    gives = int(b.coop().split(' ngive ')[1].split()[0])
    check('floor_item', 'nothing waits', gives == 0 and not b.peek(0x17741)[0], 'ngive %d ask %d' % (gives, b.peek(0x17741)[0]))


def sc_neighbour_door(room, a, b, check, out):
    """A opens a door of the room next to B's: B's save gets it, so the door is open when B goes through."""
    a.state('sw58.state'); b.state('s57.state')
    room.sync()
    a.poke16(0x400, a.peek16(0x400) | 0x4000)
    a.run(40)
    room.sync(rounds=3, frames=60)
    check('neighbour_door', "B's save word of room 0x58 has the door", room_word(b, 0x58) & 0x4000, 'word=%04X' % room_word(b, 0x58))


def sc_key_taken_twice(room, a, b, check, out):
    """Both take the same key at once (same room, same bits): the room counts it once."""
    a.state('sw58.state'); b.state('sw58.state')
    d = 0x10 // 2   # Skull Woods
    room.sync()
    for s in (a, b):
        s.poke16(0x402, s.peek16(0x402) | 0x01)
        set_keys(s, d, 1)
    a.run(40); b.run(40)
    room.sync(rounds=3, frames=60)
    check('key_taken_twice', 'one key for the room, not two', keys(a, d) == 1 and keys(b, d) == 1, 'A %d B %d' % (keys(a, d), keys(b, d)))


def sc_key_spent_twice(room, a, b, check, out):
    """Two keys in the room, both open the same door at once: one key is spent, one is left."""
    a.state('sw58.state'); b.state('sw58.state')
    d = 0x10 // 2
    room.sync()
    a.poke16(0x402, a.peek16(0x402) | 0x01); set_keys(a, d, 1)
    a.run(40)
    room.sync(rounds=2)
    b.poke16(0x402, b.peek16(0x402) | 0x04); set_keys(b, d, 2)
    b.run(40)
    room.sync(rounds=3, frames=60)
    check('key_spent_twice', 'two keys before the door', keys(a, d) == 2 and keys(b, d) == 2, 'A %d B %d' % (keys(a, d), keys(b, d)))
    for s in (a, b):
        s.poke16(0x400, s.peek16(0x400) | 0x2000)
        set_keys(s, d, 1)
    a.run(40); b.run(40)
    room.sync(rounds=3, frames=60)
    check('key_spent_twice', 'one key left, not none', keys(a, d) == 1 and keys(b, d) == 1, 'A %d B %d' % (keys(a, d), keys(b, d)))


def sc_overworld_event(room, a, b, check, out):
    """A sets off an overworld event of the area B stands in (area 0x30): B's save has it and the area is drawn."""
    a.state('ow30.state'); b.state('ow30ev2.state')
    room.sync()
    b.shot(out + '/event_b_before.bmp')
    a.poke(SAVE + 0x2B0, a.peek(SAVE + 0x2B0)[0] | 0x20)
    a.run(40)
    room.sync(rounds=3, frames=80)
    b.shot(out + '/event_b_after.bmp')
    check('overworld_event', "B's area 0x30 has the event bit", b.peek(SAVE + 0x2B0)[0] & 0x20, '%02X' % b.peek(SAVE + 0x2B0)[0])


def sc_heart_piece(room, a, b, check, out):
    """A takes the overworld heart piece of B's area: B's save has it taken."""
    a.state('ow30hp.state'); b.state('ow30hp.state')
    room.sync()
    b.shot(out + '/hp_b_before.bmp')
    a.poke(SAVE + 0x2B0, a.peek(SAVE + 0x2B0)[0] | 0x40)
    a.run(40)
    room.sync(rounds=3, frames=80)
    b.shot(out + '/hp_b_after.bmp')
    check('heart_piece', "B's area 0x30 item is taken", b.peek(SAVE + 0x2B0)[0] & 0x40, '%02X' % b.peek(SAVE + 0x2B0)[0])


def sc_ping(room, a, b, check, out):
    """A marks the map: B gets the mark and the note."""
    a.state('house2.state'); b.state('house2.state')
    room.sync()
    n = len(b.notices)
    a.cmd('ping 321 123')
    room.sync(rounds=2)
    c = b.coop()
    check('ping', "B has A's mark at 321,123", ' 1:321,123' in c.split('pings')[1], c)
    check('ping', 'B is told', any('marked the map' in t for t in b.notices[n:]), '; '.join(b.notices[n:]))


def sc_where(room, a, b, check, out):
    """Each sees where the other is: B in Tower of Hera reaches A as dungeon 0x14 + 1, room 0x87."""
    a.state('house2.state'); b.state('r87.state')
    room.sync(rounds=3)
    c = a.coop()
    w = c.split(' where ')[1].split(' pings')[0].split()[1]   # seat 1
    on, rest = w.split(':')
    v = [int(x) for x in rest.split(',')]
    check('where', "A has B's place in Tower of Hera", on == '1' and v[0] == 1 and v[1] >> 2 == 0x14 + 1 and v[2] == 0x87, w)


def sc_boss_both(room, a, b, check, out):
    """Both beat Lanmolas at once: the boss is beaten in both and nothing is given twice."""
    a.state('lan.state'); b.state('lan.state')
    room.sync()
    for s in (a, b):
        s.poke16(SAVE + 0x33 * 2, room_word(s, 0x33) | 0x0800)   # the room's boss bit (loc 133: o=0x67 bit 0x08)
    a.run(60); b.run(60)
    room.sync(rounds=4, frames=60)
    na, nb = int(a.coop().split(' ngive ')[1].split()[0]), int(b.coop().split(' ngive ')[1].split()[0])
    check('boss_both', 'nothing waits to be given twice', na == 0 and nb == 0, 'A %d B %d' % (na, nb))
    check('boss_both', 'the boss is beaten in both', room_word(a, 0x33) & 0x0800 and room_word(b, 0x33) & 0x0800)


def sc_late_join(room, a, b, check, out):
    """A finds things before B is in the room; B joins and gets them once."""
    a.state('sw58.state'); b.state('house2.state')
    a.poke16(SAVE + 0x58 * 2, room_word(a, 0x58) | 0x0030)   # Big Chest and Map Chest of Skull Woods 0x58
    a.run(60)
    room.sync(rounds=2)
    room.join(1)
    room.sync(rounds=4, frames=80)
    check('late_join', "B's save has A's two chests", room_word(b, 0x58) & 0x0030 == 0x0030, 'word=%04X' % room_word(b, 0x58))
    n = len([t for t in b.notices if 'found' in t])
    room.sync(rounds=2, frames=60)
    m = len([t for t in b.notices if 'found' in t])
    check('late_join', 'nothing given again on the next polls', m == n, '%d then %d' % (n, m))


def flag_passes(room, a, b, check, scenario, what, state_a, state_b, offset, candidates):
    """A sets the first of the candidate bits of save offset that neither has; B's save gets it."""
    a.state(state_a); b.state(state_b)
    room.sync()
    have = a.peek(SAVE + offset)[0] | b.peek(SAVE + offset)[0]
    bit = next((m for m in candidates if not have & m), 0)
    if not bit:
        check(scenario, what, False, 'every bit of %03X is set already' % offset)
        return
    a.poke(SAVE + offset, a.peek(SAVE + offset)[0] | bit)
    a.run(40)
    room.sync(rounds=3, frames=80)
    v = b.peek(SAVE + offset)[0]
    check(scenario, what, v & bit, '%03X bit %02X: %02X' % (offset, bit, v))


def sc_dungeon_items(room, a, b, check, out):
    """Big keys, maps and compasses found by A are B's too."""
    for o, name in ((0x366, 'big key'), (0x367, 'big key'), (0x368, 'map'), (0x369, 'map'), (0x364, 'compass'), (0x365, 'compass')):
        flag_passes(room, a, b, check, 'dungeon_items', "B gets A's %s (%03X)" % (name, o), 'house2.state', 'house2.state',
                    o, (0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80))


def sc_pendants_crystals(room, a, b, check, out):
    """A pendant and a crystal won by A count for B."""
    flag_passes(room, a, b, check, 'pendants_crystals', "B gets A's pendant", 'house2.state', 'r87.state', 0x374, (0x01, 0x02, 0x04))
    flag_passes(room, a, b, check, 'pendants_crystals', "B gets A's crystal", 'house2.state', 'r87.state', 0x37A,
                (0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40))


AREAS = [   # (state B stands in, area): an event set off by A in the area B is in
    ('ow1b.state', 0x1B, 'Hyrule Castle'),
    ('ow47.state', 0x47, 'Turtle Rock'),
    ('ow18.state', 0x18, 'Kakariko'),
    ('ow35b.state', 0x35, 'Lake Hylia'),
    ('ow81.state', 0x81, 'Zora'),
    ('ow28.state', 0x28, 'area 0x28'),
]


def sc_overworld_areas(room, a, b, check, out):
    """An overworld area's flags set by A, far away, reach B standing in that area; B's picture is kept for a look."""
    for st, area, name in AREAS:
        a.state('house2.state'); b.state(st)
        room.sync()
        if b.peek(0x8A)[0] != area:
            check('overworld_areas', name, False, '%s is in area %02X' % (st, b.peek(0x8A)[0]))
            continue
        o = 0x280 + area
        have = b.peek(SAVE + o)[0] | a.peek(SAVE + o)[0]
        bit = next((m for m in (0x20, 0x02, 0x80, 0x04, 0x08, 0x01) if not have & m), 0)
        if not bit:
            check('overworld_areas', name, False, 'no free bit in %03X' % o)
            continue
        a.poke(SAVE + o, a.peek(SAVE + o)[0] | bit)
        a.run(40)
        room.sync(rounds=3, frames=80)
        b.shot(out + '/area_%02X.bmp' % area)
        v = b.peek(SAVE + o)[0]
        check('overworld_areas', "B in %s gets the area's bit %02X" % (name, bit), v & bit, '%02X' % v)


def sc_chest_both(room, a, b, check, out):
    """Both open the same chest in the same frame: each has it open, nobody is given the item a second time."""
    a.state('sw58.state'); b.state('sw58.state')
    room.sync()
    for s in (a, b):
        s.poke16(0x402, s.peek16(0x402) | 0x200)   # Map Chest of Skull Woods 0x58 (save bit 0x20)
    a.run(20); b.run(20)
    n = [len([t for t in s.notices if 'found' in t.lower()]) for s in (a, b)]
    room.sync(rounds=4, frames=60)
    gives = [int(s.coop().split(' ngive ')[1].split()[0]) for s in (a, b)]
    m = [len([t for t in s.notices if 'found' in t.lower()]) for s in (a, b)]
    check('chest_both', 'nothing waits to be given', gives == [0, 0], 'A %d B %d' % tuple(gives))
    check('chest_both', "nobody is told of the other's find", m == n, '%s then %s' % (n, m))
    check('chest_both', 'the chest stays open in both', all(s.peek16(0x402) & 0x200 for s in (a, b)))


def sc_three_seats(room, a, b, check, out):
    """Three players: A's chest elsewhere reaches B and C; C's door reaches A and B."""
    sims = room.sims
    a, b, c = sims[0], sims[1], sims[2]
    a.state('sw58.state'); b.state('house2.state'); c.state('r87.state')
    room.sync()
    a.poke16(0x402, a.peek16(0x402) | 0x200)
    c.poke16(SAVE + 0x77 * 2, room_word(c, 0x77) | 0x0010)   # Tower of Hera 0x77, map chest
    for s in sims:
        s.run(30)
    a.cmd('entrance 0x00'); a.run(10)   # A leaves: its room is saved
    room.sync(rounds=4, frames=80)
    for s, n in ((b, 'B'), (c, 'C')):
        check('three_seats', "%s's save has A's chest" % n, room_word(s, 0x58) & 0x0020, '%04X' % room_word(s, 0x58))
    for s, n in ((a, 'A'), (b, 'B')):
        check('three_seats', "%s's save has C's chest" % n, room_word(s, 0x77) & 0x0010, '%04X' % room_word(s, 0x77))


def sc_quiet_catch_up(room, a, b, check, out):
    """B stops polling while A finds things; when B polls again it gets all of them, once."""
    a.state('house2.state'); b.state('house2.state')
    room.sync()
    for o, m in ((0x58 * 2, 0x30), (0x59 * 2, 0x10), (0x57 * 2, 0x30)):
        a.poke(SAVE + o, a.peek(SAVE + o)[0] | m)
        a.run(30)
        for _ in range(3):
            room.poll(0)
            a.run(30)
    room.sync(rounds=5, frames=80)
    words = [room_word(b, r) for r in (0x58, 0x59, 0x57)]
    check('quiet_catch_up', "B has A's five checks", words[0] & 0x30 == 0x30 and words[1] & 0x10 and words[2] & 0x30 == 0x30,
          ' '.join('%04X' % w for w in words))
    gives = int(b.coop().split(' ngive ')[1].split()[0])
    check('quiet_catch_up', 'nothing left waiting', gives == 0, str(gives))


def rupees(sim):
    return sim.peek16(SAVE + 0x360)


def sc_rupees_shared(room, a, b, check, out):
    """Rupees shared (the default): what A gains, B gains."""
    a.state('house2.state'); b.state('house2.state')
    room.sync(rounds=3)
    before = rupees(b)
    a.poke16(SAVE + 0x360, rupees(a) + 50)
    a.run(30)
    room.sync(rounds=3, frames=60)
    check('rupees_shared', 'B gains 50 too', rupees(b) == min(999, before + 50), '%d then %d' % (before, rupees(b)))


def sc_rupees_own(room, a, b, check, out):
    """Rupees own: what A gains stays A's."""
    a.state('house2.state'); b.state('house2.state')
    room.sync(rounds=3)
    before = rupees(b)
    a.poke16(SAVE + 0x360, rupees(a) + 50)
    a.run(30)
    room.sync(rounds=3, frames=60)
    check('rupees_own', "B's rupees stay", rupees(b) == before, '%d then %d' % (before, rupees(b)))


def sc_where_cave(room, a, b, check, out):
    """B in a house: A has B's place there (indoors, no dungeon, room 0x104)."""
    a.state('ow30.state'); b.state('house2.state')
    room.sync(rounds=3)
    w = a.coop().split(' where ')[1].split(' pings')[0].split()[1]
    on, rest = w.split(':')
    v = [int(x) for x in rest.split(',')]
    check('where_cave', "A has B's place in Link's house", on == '1' and v[0] == 1 and v[1] & 2 and v[1] >> 2 == 0 and v[2] == 0x104, w)


def sc_cave_picture(room, a, b, check, out):
    """A cave room is drawn from memory for the map, and the map is drawn with it."""
    a.state('house2.state')
    a.run(10)
    got = [l for l in a.cmd('cave ' + out + '/cave_house.bmp') if l.startswith('CAVE ')]
    f = got[0].split() if got else ['CAVE', '-1', '-1', '0']
    check('cave_picture', "Link's house is drawn", int(f[1]) == 0x104 and int(f[2]) >= 0 and int(f[3], 16), ' '.join(f))
    a.cmd('mapshot ' + out + '/map_house.bmp')
    check('cave_picture', 'the map picture is written', os.path.getsize(out + '/map_house.bmp') > 1000)
    a.state('ow30.state')
    a.run(10)
    got = [l for l in a.cmd('cave') if l.startswith('CAVE ')]
    check('cave_picture', 'nothing is drawn outdoors', got and got[0].split()[1] == '-1', got[0] if got else '')


# ---- playing with the pad: Link walks a path over the room's collision map and presses buttons ----

PAD_U, PAD_D, PAD_L, PAD_R, PAD_A = 0x10, 0x20, 0x40, 0x80, 0x100   # pc_emu.h
ATTRS = 0x12000        # $7F2000: the room's tile attributes, 64 x 64


def link_at(sim):
    b = sim.peek(0x20, 4)
    return (b[2] | b[3] << 8) & 0x1FF, (b[0] | b[1] << 8) & 0x1FF


def put_link(sim, x, y):
    """Link to (x, y) in the room, as if he had dropped there (a spot the room's doors do not reach)."""
    sim.poke16(0x22, sim.peek16(0x22) & ~0x1FF | x)
    sim.poke16(0x20, sim.peek16(0x20) & ~0x1FF | y)
    sim.run(10)


def path(sim, goal):
    """Spots 4 px apart from Link's to goal (his top left, in the room's pixels) where his body, 16 x 16 from 8 px down,
    meets no wall, and the middle of his feet is over no hole (he may lean over one, as he does in the game)."""
    at = sim.peek(ATTRS, 0x1000)
    tile = lambda px, py: at[(py >> 3) * 64 + (px >> 3)] if 0 <= px < 512 and 0 <= py < 512 else 1
    def free(x, y):
        for px in (x, x + 7, x + 15):
            for py in (y + 8, y + 15, y + 23):
                a = tile(px, py)
                if not (a in (0x00, 0x20) or 0x80 <= a <= 0x8F):   # floor, a hole, a passage between quarters
                    return False
        return tile(x + 8, y + 18) != 0x20
    x, y = link_at(sim)
    start, goal = (x & ~3, y & ~3), (goal[0] & ~3, goal[1] & ~3)
    prev, q = {start: None}, deque([start])
    while q and goal not in prev:
        c = q.popleft()
        for d in ((4, 0), (-4, 0), (0, 4), (0, -4)):
            n = (c[0] + d[0], c[1] + d[1])
            if n not in prev and free(*n):
                prev[n] = c
                q.append(n)
    if goal not in prev:
        return None
    p, c = [], goal
    while c:
        p.append(c)
        c = prev[c]
    return p[::-1]


def playing(sim):
    return sim.peek(0x10, 2) in ([7, 0], [9, 0])


def settle(sim, limit=400):
    sim.cmd('pad 0')
    for _ in range(limit):
        if playing(sim):
            return True
        sim.run(1)
    return False


def walk(sim, goal, tries=6):
    """Walks Link to goal (pixels in the room) with the pad. A scroll between a room's quarters moves him on its own: it is waited out
    and the path made again from where he is. Returns '' or what went wrong."""
    for _ in range(tries):
        settle(sim)
        p = path(sim, goal)
        if not p:
            return 'no path from %s to %s' % (link_at(sim), goal)
        done = True
        for tx, ty in p[1:]:
            for _ in range(30):
                if not playing(sim):
                    done = False
                    break
                x, y = link_at(sim)
                dx, dy = tx - x, ty - y
                if abs(dx) < 2 and abs(dy) < 2:
                    break
                sim.cmd('pad %d' % ((PAD_R if dx > 1 else PAD_L if dx < -1 else 0) | (PAD_D if dy > 1 else PAD_U if dy < -1 else 0)))
                sim.run(1)
            else:
                done = False
            if not done:
                break
        sim.cmd('pad 0')
        if done:
            return ''
    return 'stuck at %s on the way to %s' % (link_at(sim), goal)


def open_chest(sim):
    """Link facing the chest above him: A, then A through the item's text until he can move again."""
    sim.cmd('press %d 12' % PAD_U)
    sim.cmd('press %d 4' % PAD_A)
    for _ in range(12):
        sim.run(20)
        if playing(sim) and sim.peek(0x2E4)[0] == 0:
            sim.run(20)
            if playing(sim):
                break
        sim.cmd('press %d 4' % PAD_A)
    settle(sim)


def push_until(sim, pad, cond, frames=120):
    """Holds pad until cond(sim) or frames pass; True if cond came."""
    sim.cmd('pad %d' % pad)
    for _ in range(frames // 2):
        sim.run(2)
        if cond(sim):
            sim.cmd('pad 0')
            return True
    sim.cmd('pad 0')
    return False


def gives_waiting(sim):
    return int(sim.coop().split(' ngive ')[1].split()[0])


HOUSE_CHEST = (448, 440)   # Link's house (room 0x104): below its chest (index 0, $0402 bit 0x0100, loc 235)
SW_DOOR_STAND = (376, 440)   # Skull Woods 0x58: above door 2, a small key door in the bottom wall ($0400 bit 0x2000)


def sc_play_chest(room, a, b, check, out):
    """A walks to the chest in Link's house and opens it with A; B stands in the house."""
    a.state('house2.state'); b.state('house2.state')
    room.sync()
    n = len(b.notices)
    err = walk(a, HOUSE_CHEST)
    check('play_chest', 'A walks to the chest', not err, err)
    open_chest(a)
    check('play_chest', "A's game opens it", a.peek16(0x402) & 0x100, '$0402=%04X' % a.peek16(0x402))
    room.sync(rounds=3, frames=60)
    b.run(60)
    b.shot(out + '/play_chest_b.bmp')
    check('play_chest', 'it opens in front of B', b.peek16(0x402) & 0x100, '$0402=%04X' % b.peek16(0x402))
    check('play_chest', 'B is told what A found', any('found' in t for t in b.notices[n:]), '; '.join(b.notices[n:]))
    check('play_chest', 'nothing waits', gives_waiting(b) == 0 and not b.peek(0x17741)[0])


def sc_play_dungeon_chest(room, a, b, check, out):
    """A slips between the holes of Skull Woods 0x58 to the Map Chest and opens it; B stands in the room."""
    a.state('sw58.state'); b.state('sw58.state')
    room.sync()
    n = len(b.notices)
    err = walk(a, (448, 332))
    check('play_dungeon_chest', 'A walks between the holes to the chest', not err and a.peek16(0xA0) == 0x58, err)
    open_chest(a)
    check('play_dungeon_chest', "A's game opens it and saves it", a.peek16(0x402) & 0x200 and room_word(a, 0x58) & 0x20,
          '$0402=%04X word %04X' % (a.peek16(0x402), room_word(a, 0x58)))
    room.sync(rounds=3, frames=60)
    b.run(60)
    b.shot(out + '/play_dungeon_chest_b.bmp')
    check('play_dungeon_chest', 'it opens in front of B', b.peek16(0x402) & 0x200, '$0402=%04X' % b.peek16(0x402))
    check('play_dungeon_chest', 'B is told what A found', any('found' in t for t in b.notices[n:]), '; '.join(b.notices[n:]))
    check('play_dungeon_chest', 'nothing waits', gives_waiting(b) == 0 and not b.peek(0x17741)[0])


def sc_play_chest_both(room, a, b, check, out):
    """Both walk to the house chest and open it before a poll: each gets the item from it, nobody a second time."""
    a.state('house2.state'); b.state('house2.state')
    room.sync()
    for s in (a, b):
        err = walk(s, HOUSE_CHEST)
        check('play_chest_both', '%s walks to the chest' % s.name, not err, err)
        open_chest(s)
    n = [len([t for t in s.notices if 'found' in t]) for s in (a, b)]
    room.sync(rounds=4, frames=60)
    m = [len([t for t in s.notices if 'found' in t]) for s in (a, b)]
    check('play_chest_both', 'both opened it', all(s.peek16(0x402) & 0x100 for s in (a, b)))
    check('play_chest_both', "nobody is given the other's find", m == n, '%s then %s' % (n, m))
    check('play_chest_both', 'nothing waits', [gives_waiting(s) for s in (a, b)] == [0, 0])


def room_keys(room, a, b, d, k):
    """The room's count for dungeon d made k: A finds them after the first poll, so they reach the server as found."""
    room.sync()
    set_keys(a, d, k)
    a.run(40)
    room.sync(rounds=3, frames=40)


def open_sw_door(sim):
    err = walk(sim, SW_DOOR_STAND)
    if err:
        return err
    if not push_until(sim, PAD_D, lambda s: s.peek16(0x400) & 0x2000):
        return 'the door did not open: $0400=%04X keys %d' % (sim.peek16(0x400), sim.peek(SAVE + 0x36F)[0])
    settle(sim)
    return ''


def sc_play_key_door(room, a, b, check, out):
    """A walks into Skull Woods' key door with the room's one key; B stands in the room."""
    a.state('s58.state'); b.state('s58.state')
    d = 0x10 // 2
    room_keys(room, a, b, d, 1)
    check('play_key_door', 'B has the key A found', b.peek(SAVE + 0x36F)[0] == 1, str(b.peek(SAVE + 0x36F)[0]))
    err = open_sw_door(a)
    check('play_key_door', "A's game opens the door and spends the key", not err and a.peek(SAVE + 0x36F)[0] == 0, err)
    room.sync(rounds=3, frames=60)
    b.run(60)
    b.shot(out + '/play_key_door_b.bmp')
    check('play_key_door', 'it opens in front of B', b.peek16(0x400) & 0x2000 and b.peek16(0x68C) & 0x2000,
          '$0400=%04X $068C=%04X' % (b.peek16(0x400), b.peek16(0x68C)))
    check('play_key_door', 'B has no key left either', b.peek(SAVE + 0x36F)[0] == 0, str(b.peek(SAVE + 0x36F)[0]))


def sc_play_partner_door(room, a, b, check, out):
    """A opens the key door; B, with no key, walks through it into the room below."""
    a.state('s58.state'); b.state('s58.state')
    d = 0x10 // 2
    room_keys(room, a, b, d, 1)
    err = open_sw_door(a)
    check('play_partner_door', 'A opens the door', not err, err)
    room.sync(rounds=3, frames=60)
    b.run(60)
    err = walk(b, SW_DOOR_STAND)
    went = not err and push_until(b, PAD_D, lambda s: s.peek16(0xA0) == 0x68, frames=240)
    settle(b)
    b.shot(out + '/play_partner_door_b.bmp')
    check('play_partner_door', 'B goes through into room 0x68', went, err or 'room %X' % b.peek16(0xA0))
    check('play_partner_door', 'no key spent', b.peek(SAVE + 0x36F)[0] == 0 and keys(b, d) == keys(a, d),
          'B %d A %d' % (keys(b, d), keys(a, d)))


def sc_play_key_door_both(room, a, b, check, out):
    """Both open the same key door with the room's one key before a poll: the key is spent once."""
    a.state('s58.state'); b.state('s58.state')
    d = 0x10 // 2
    room_keys(room, a, b, d, 2)
    for s in (a, b):
        err = open_sw_door(s)
        check('play_key_door_both', '%s opens the door' % s.name, not err, err)
    room.sync(rounds=4, frames=60)
    check('play_key_door_both', 'one key left for both', [s.peek(SAVE + 0x36F)[0] for s in (a, b)] == [1, 1],
          'A %d B %d' % (a.peek(SAVE + 0x36F)[0], b.peek(SAVE + 0x36F)[0]))


def sc_play_floor_key(room, a, b, check, out):
    """A walks onto the small key lying in Tower of Hera's Basement Cage (room 0x87; reached from the floor above, so A
    is put inside); B stands in the room."""
    a.state('r87b.state'); b.state('r87b.state')
    room.sync()
    put_link(a, 104, 400)
    err = walk(a, (128, 408))
    a.run(30)
    check('play_floor_key', "A's game picks it up", not err and a.peek16(0x402) & 0x4000 and a.peek(SAVE + 0x36F)[0] == 1,
          err or '$0402=%04X keys %d' % (a.peek16(0x402), a.peek(SAVE + 0x36F)[0]))
    room.sync(rounds=4, frames=80)
    b.run(60)
    b.shot(out + '/play_floor_key_b.bmp')
    check('play_floor_key', "it is gone from B's room", floor_sprites(b, 0xEB) == 0, str(floor_sprites(b, 0xEB)))
    check('play_floor_key', 'B has the key too', b.peek(SAVE + 0x36F)[0] == 1, str(b.peek(SAVE + 0x36F)[0]))
    check('play_floor_key', 'nothing waits', gives_waiting(b) == 0 and not b.peek(0x17741)[0])


def where_on(sim, seat):
    w = sim.coop().split(' where ')[1].split(' pings')[0].split()[seat]
    return w.split(':')[0] == '1'


def sc_restart(room, a, b, check, out):
    """B's game is closed and opened again from an older save while A plays on: back in the room, B gets what A found
    meanwhile, once, and nothing B had is lost."""
    a.state('sw58.state'); b.state('house2.state')
    room.sync()
    a.poke16(SAVE + 0x57 * 2, room_word(a, 0x57) | 0x0030)   # two chests of Skull Woods 0x57, found while B is away
    a.run(40)
    room.sync_some([0], rounds=2)
    b = room.restart(1, 'house2.state', room.exe, room.lab)
    room.sync(rounds=4, frames=80)
    check('restart', "B has A's two chests after coming back", room_word(b, 0x57) & 0x30 == 0x30, '%04X' % room_word(b, 0x57))
    n = len([t for t in b.notices if 'found' in t])
    room.sync(rounds=2, frames=60)
    m = len([t for t in b.notices if 'found' in t])
    check('restart', 'nothing given again on the next polls', m == n and gives_waiting(b) == 0, '%d then %d' % (n, m))
    check('restart', 'A sees B again', where_on(room.sims[0], 1))


def sc_away(room, a, b, check, out):
    """A stops polling (no network): after 15 s B no longer shows A on the map; A back, A shows again and gets what B
    found meanwhile."""
    a.state('sw58.state'); b.state('house2.state')
    room.sync(rounds=3)
    check('away', 'B shows A while A plays', where_on(b, 0))
    b.poke16(SAVE + 0x59 * 2, room_word(b, 0x59) | 0x0010)   # Skull Woods 0x59, Bridge Room
    b.run(40)
    room.sync_some([1], rounds=1)
    time.sleep(17)
    room.sync_some([1], rounds=2)
    check('away', 'B stops showing A', not where_on(b, 0), b.coop())
    room.sync(rounds=3, frames=60)
    check('away', 'A back: B shows A again', where_on(b, 0))
    check('away', "A has B's chest", room_word(a, 0x59) & 0x10, '%04X' % room_word(a, 0x59))


def sc_leave(room, a, b, check, out):
    """A leaves the room for good; B plays on; a new player C takes the free seat and starts with everything."""
    a.state('sw58.state'); b.state('house2.state')
    room.sync()
    a.poke16(SAVE + 0x58 * 2, room_word(a, 0x58) | 0x0020)
    a.run(40)
    room.sync(rounds=2)
    room.post('leave', {'token': room.tokens[0]})
    room.sync_some([1], rounds=2)
    check('leave', 'B no longer shows A', not where_on(b, 0))
    b.poke16(SAVE + 0x59 * 2, room_word(b, 0x59) | 0x0010)
    b.run(40)
    room.sync_some([1], rounds=2)
    c = room.sims[2]
    c.state('house2.state')
    got = room.post('join', dict(room.player(2), code=room.code))   # another device: the server gives it the free seat, 0
    room.sims[0], room.sims[2] = c, a
    room.tokens[0], room.since[0] = got['token'], 0
    c.cmd('seat 0')
    room.sync(rounds=4, frames=80)
    check('leave', "the new player has A's chest and B's", room_word(c, 0x58) & 0x20 and room_word(c, 0x59) & 0x10,
          '58 %04X 59 %04X, %d waiting, asked %d, %s' % (room_word(c, 0x58), room_word(c, 0x59), gives_waiting(c),
                                                     c.peek(0x17741)[0], '; '.join(c.notices)))


def rom_with_item(lab, out, loc, item):
    """A copy of the lab's ROM with another item at an ALttP location (its address from core/coop/smz3_coop_z3map.c)."""
    import re
    src = open(os.path.join(ROOT, 'core', 'coop', 'smz3_coop_z3map.c')).read()
    body = re.sub(r'/\*.*?\*/', '', re.search(r'smz_coop_z3_item_addr\[\] = \{(.*?)\};', src, re.S).group(1), flags=re.S)
    at = [int(x, 0) for x in body.split(',') if x.strip()][loc]
    rom = bytearray(open(os.path.join(lab, 'base.sfc'), 'rb').read())
    rom[at] = item
    path = os.path.join(out, 'loc%d_item%02X.sfc' % (loc, item))
    open(path, 'wb').write(rom)
    return path


def sc_play_key_chest_both(room, a, b, check, out):
    """A small key in Skull Woods' Map Chest (a ROM changed for it): both open the chest before a poll, one key counts."""
    a.state('sw58.state'); b.state('sw58.state')
    room.sync(rounds=3)
    for s in (a, b):
        err = walk(s, (448, 332))
        check('play_key_chest_both', '%s walks to the chest' % s.name, not err, err)
        open_chest(s)
        check('play_key_chest_both', "%s's game gives the key" % s.name, s.peek(SAVE + 0x36F)[0] == 1, str(s.peek(SAVE + 0x36F)[0]))
    room.sync(rounds=4, frames=60)
    check('play_key_chest_both', 'one key for both', [s.peek(SAVE + 0x36F)[0] for s in (a, b)] == [1, 1],
          'A %d B %d' % (a.peek(SAVE + 0x36F)[0], b.peek(SAVE + 0x36F)[0]))


def sc_map_head(room, a, b, check, out):
    """B opens the game's world map while A is outdoors: B's map has A's head where A is, in seat 0's colour."""
    a.state('ow30.state'); b.state('ow28.state')
    room.sync(rounds=3)
    ax, ay = a.peek16(0x22), a.peek16(0x20)
    b.cmd('press 0x200 6')
    b.run(150)
    room.sync(rounds=2)
    b.run(2)
    h = b.peek(0x17900, 8)
    b.shot(out + '/map_head_b.bmp')
    check('map_head', "B's map has one head, at A's place", h[0] == 1 and h[2] | h[3] << 8 == ax and h[4] | h[5] << 8 == ay,
          ' '.join('%02X' % x for x in h) + ' A at %d,%d' % (ax, ay))
    check('map_head', 'the head is in the colour of seat 0', h[6] == 0x38, '%02X' % h[6])


def sc_died(room, a, b, check, out):
    """A dies: B is told once."""
    a.state('ow30.state'); b.state('house2.state')
    room.sync()
    n = len(b.notices)
    a.poke(0x10, 0x12)
    a.run(4)
    room.sync(rounds=3)
    told = [t for t in b.notices[n:] if 'died' in t]
    check('died', 'B is told A died, once', len(told) == 1, '; '.join(b.notices[n:]))


def sc_older_save(room, a, b, check, out):
    """B finds two chests, then the game is opened again from a save made before: B gets them back from the room."""
    a.state('house2.state'); b.state('sw58.state')
    room.sync()
    b.poke16(SAVE + 0x57 * 2, room_word(b, 0x57) | 0x0030)
    b.run(40)
    room.sync(rounds=4, frames=80)
    check('older_save', 'A has the chests B found', room_word(room.sims[0], 0x57) & 0x30 == 0x30, '%04X' % room_word(room.sims[0], 0x57))
    b = room.restart(1, 'sw58.state', room.exe, room.lab)
    room.sync(rounds=4, frames=80)
    check('older_save', 'B has its own chests again after the older save', room_word(b, 0x57) & 0x30 == 0x30, '%04X' % room_word(b, 0x57))


def sc_three_same_room(room, a, b, check, out):
    """Three in one room: A's chest and A's key door open live in front of B and C, and all three keep one key count."""
    sims = room.sims
    c = sims[2]
    d = 0x10 // 2   # Skull Woods: room 0x58's door 1 (small key) is bit 0x4000
    for s in sims:
        s.state('sw58.state')
        set_keys(s, d, 1)
    room.sync()
    a.poke16(0x402, a.peek16(0x402) | 0x200)
    a.poke16(0x400, a.peek16(0x400) | 0x4000)
    set_keys(a, d, 0)
    a.run(40)
    room.sync(rounds=3, frames=60)
    for s, n in ((b, 'B'), (c, 'C')):
        check('three_same_room', "%s's chest is open" % n, s.peek16(0x402) & 0x200, '$0402=%04X' % s.peek16(0x402))
        check('three_same_room', "%s's key door is open" % n, s.peek16(0x400) & 0x4000 and s.peek16(0x68C) & 0x4000,
              '$0400=%04X $068C=%04X' % (s.peek16(0x400), s.peek16(0x68C)))
    k = [keys(s, d) for s in sims]
    check('three_same_room', 'one key count for the three', k[0] == k[1] == k[2] == 0, 'A %d B %d C %d' % tuple(k))


def sc_three_key_spent(room, a, b, check, out):
    """Three players open the same key door at once with two keys in the room: one key is spent, one is left for all."""
    sims = room.sims
    c = sims[2]
    d = 0x10 // 2
    for s in sims:
        s.state('sw58.state')
    room.sync()
    a.poke16(0x402, a.peek16(0x402) | 0x01); set_keys(a, d, 1)
    a.run(40)
    room.sync(rounds=2)
    b.poke16(0x402, b.peek16(0x402) | 0x04); set_keys(b, d, 2)
    b.run(40)
    room.sync(rounds=3, frames=60)
    k = [keys(s, d) for s in sims]
    check('three_key_spent', 'two keys before the door', k == [2, 2, 2], 'A %d B %d C %d' % tuple(k))
    for s in sims:
        s.poke16(0x400, s.peek16(0x400) | 0x2000)
        set_keys(s, d, 1)
    for s in sims:
        s.run(40)
    room.sync(rounds=3, frames=60)
    k = [keys(s, d) for s in sims]
    check('three_key_spent', 'one key left for the three, not none', k == [1, 1, 1], 'A %d B %d C %d' % tuple(k))


def sc_three_notices(room, a, b, check, out):
    """A marks the map and dies: B and C get the mark and are told each once."""
    sims = room.sims
    c = sims[2]
    a.state('ow30.state'); b.state('house2.state'); c.state('sw58.state')
    room.sync()
    n = {id(s): len(s.notices) for s in (b, c)}
    a.cmd('ping 321 123')
    room.sync(rounds=2)
    a.poke(0x10, 0x12)
    a.run(4)
    room.sync(rounds=3)
    for s, name in ((b, 'B'), (c, 'C')):
        new = s.notices[n[id(s)]:]
        check('three_notices', "%s has A's mark" % name, ' 1:321,123' in s.coop().split('pings')[1], s.coop())
        check('three_notices', '%s is told of the mark' % name, any('marked the map' in t for t in new), '; '.join(new))
        check('three_notices', '%s is told A died, once' % name, len([t for t in new if 'died' in t]) == 1, '; '.join(new))


def sc_three_map_heads(room, a, b, check, out):
    """A and C outdoors, B opens the game's world map: two heads, at A's and C's places, in seats 0 and 2's colours."""
    sims = room.sims
    c = sims[2]
    a.state('ow30.state'); b.state('ow28.state'); c.state('ow30.state')
    c.poke16(0x22, c.peek16(0x22) + 32)
    room.sync(rounds=3)
    want = {0x38: (a.peek16(0x22), a.peek16(0x20)), 0x36: (c.peek16(0x22), c.peek16(0x20))}
    b.cmd('press 0x200 6')
    b.run(150)
    room.sync(rounds=2)
    b.run(2)
    h = b.peek(0x17900, 14)
    b.shot(out + '/three_map_heads_b.bmp')
    got = {h[2 + 6 * i + 4]: (h[2 + 6 * i] | h[3 + 6 * i] << 8, h[4 + 6 * i] | h[5 + 6 * i] << 8) for i in range(min(h[0], 2))}
    check('three_map_heads', "B's map has two heads", h[0] == 2, ' '.join('%02X' % x for x in h))
    check('three_map_heads', "each at its player's place, in its seat's colour", got == want, '%s want %s' % (got, want))


SCENARIOS = [
    ('chest_same_room', sc_chest_same_room, None),
    ('door_same_room', sc_door_same_room, None),
    ('neighbour_door', sc_neighbour_door, None),
    ('key_taken_twice', sc_key_taken_twice, None),
    ('key_spent_twice', sc_key_spent_twice, None),
    ('overworld_event', sc_overworld_event, None),
    ('heart_piece', sc_heart_piece, None),
    ('ping', sc_ping, None),
    ('where', sc_where, None),
    ('boss_both', sc_boss_both, None),
    ('late_join', sc_late_join, 1),
    ('dungeon_items', sc_dungeon_items, None),
    ('pendants_crystals', sc_pendants_crystals, None),
    ('overworld_areas', sc_overworld_areas, None),
    ('chest_both', sc_chest_both, None),
    ('three_seats', sc_three_seats, None),
    ('quiet_catch_up', sc_quiet_catch_up, None),
    ('rupees_shared', sc_rupees_shared, None),
    ('rupees_own', sc_rupees_own, None),
    ('where_cave', sc_where_cave, None),
    ('cave_picture', sc_cave_picture, None),
    ('bomb_wall', sc_bomb_wall, None),
    ('blast_wall', sc_blast_wall, None),
    ('shutter_notice', sc_shutter_notice, None),
    ('room_event_notice', sc_room_event_notice, None),
    ('area_notice', sc_area_notice, None),
    ('bombed_entrance', sc_bombed_entrance, None),
    ('floor_item', sc_floor_item, None),
    ('play_chest', sc_play_chest, None),
    ('play_chest_both', sc_play_chest_both, None),
    ('play_dungeon_chest', sc_play_dungeon_chest, None),
    ('play_key_door', sc_play_key_door, None),
    ('play_partner_door', sc_play_partner_door, None),
    ('play_key_door_both', sc_play_key_door_both, None),
    ('play_floor_key', sc_play_floor_key, None),
    ('play_key_chest_both', sc_play_key_chest_both, None),
    ('restart', sc_restart, None),
    ('away', sc_away, None),
    ('leave', sc_leave, 2),
    ('map_head', sc_map_head, None),
    ('died', sc_died, None),
    ('older_save', sc_older_save, None),
    ('three_same_room', sc_three_same_room, None),
    ('three_key_spent', sc_three_key_spent, None),
    ('three_notices', sc_three_notices, None),
    ('three_map_heads', sc_three_map_heads, None),
]
SEATS = {'three_seats': 3, 'leave': 3, 'three_same_room': 3, 'three_key_spent': 3, 'three_notices': 3, 'three_map_heads': 3}
OPTIONS = {'rupees_own': {'rupees': 'own'}}
ROMS = {'play_key_chest_both': (275, 0x24)}   # scenario: (location, item) changed in the lab's ROM


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--lab', required=True, help='folder with base.sfc and the .state files')
    ap.add_argument('--server', default=os.environ.get('SMZ3_COOP_SERVER'), help='the co-op server, e.g. a staging one')
    ap.add_argument('--exe', default=os.path.join(ROOT, 'build', 'coop-regress', 'coopsim'))
    ap.add_argument('--out', default=os.path.join(ROOT, 'build', 'coop-regress', 'out'))
    ap.add_argument('only', nargs='*')
    o = ap.parse_args()
    if not o.server:
        ap.error('--server or SMZ3_COOP_SERVER is needed')
    os.makedirs(o.out, exist_ok=True)
    check = Check()
    for name, fn, join in SCENARIOS:
        if o.only and name not in o.only:
            continue
        print(name)
        rom = rom_with_item(os.path.abspath(o.lab), os.path.abspath(o.out), *ROMS[name]) if name in ROMS else None
        sims = [Sim(o.exe, os.path.abspath(o.lab), 'ABCD'[i], rom) for i in range(SEATS.get(name, 2))]
        room = None
        try:
            room = Room(o.server, sims)
            room.exe, room.lab = o.exe, os.path.abspath(o.lab)
            room.open(join=join, **OPTIONS.get(name, {}))
            fn(room, sims[0], sims[1], check, os.path.abspath(o.out))
        except Exception as e:
            check(name, 'ran', False, repr(e))
        finally:
            for s in set(sims) | set(room.sims if room else []):
                s.close()
    bad = [r for r in check.results if not r[2]]
    print('\n%d checks, %d failed' % (len(check.results), len(bad)))
    for r in bad:
        print('  FAIL %s: %s  %s' % (r[0], r[1], r[3]))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
