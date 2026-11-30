#!/usr/bin/env python3
"""Generate hardware/kicad-battery/bt-step-battery.kicad_sch from the netlist in this file.

Battery variant of the BT-Step board (copied from hardware/kicad/gen and extended; the original is not touched).
Differences from the base board are marked "battery variant" below:
  BQ25798 buck-boost charger with power path between VBUS_IN and a new VSYS rail, battery connector J5,
  ship FET Q1, four battery-level LEDs, charger I2C on its own bus. The 3V3 buck and the VMOT eFuse now run
  from VSYS, so the board works from USB, from the battery, or from USB with no battery fitted.

Every symbol pin is tied to a net by pin number. Signals become local labels,
power nets become power symbols, and unused pins get no-connect flags.
No wires are drawn; connectivity comes from labels, which keeps the generator
simple and the netlist auditable.

Run:  .venv/bin/python hardware/kicad-battery/gen/gen_schematic.py
Needs: kiutils (in the project venv).
"""
import copy
import os
import sys
import uuid
from collections import defaultdict

from kiutils.schematic import Schematic
from kiutils.symbol import SymbolLib
from kiutils.items.schitems import SchematicSymbol, LocalLabel, NoConnect, SymbolInstance, Text
from kiutils.items.common import Position, Property, Effects, Font, Justify, PageSettings, TitleBlock

HERE = os.path.dirname(os.path.abspath(__file__))
KDIR = os.path.dirname(HERE)
LIBDIR = os.path.join(KDIR, 'lib')
OUT = os.path.join(KDIR, 'bt-step-battery.kicad_sch')

POWER_NETS = ['GND', '+3V3', 'VBUS_IN', 'VMOT', 'VBUS_OUT', 'VSYS', 'VBAT']
RAILS = POWER_NETS[1:]
G = 1.27


def uid():
    return str(uuid.uuid4())


def snap(v):
    return round(round(v / G) * G, 4)


# --------------------------------------------------------------------------- libraries
RAIL_TMPL = '''  (symbol "{n}" (power) (pin_names (offset 0)) (in_bom yes) (on_board yes)
    (property "Reference" "#PWR" (id 0) (at 0 -3.81 0) (effects (font (size 1.27 1.27)) hide))
    (property "Value" "{n}" (id 1) (at 0 3.556 0) (effects (font (size 1.27 1.27))))
    (property "Footprint" "" (id 2) (at 0 0 0) (effects (font (size 1.27 1.27)) hide))
    (property "Datasheet" "" (id 3) (at 0 0 0) (effects (font (size 1.27 1.27)) hide))
    (symbol "{n}_0_1"
      (polyline (pts (xy -0.762 1.27) (xy 0 2.54)) (stroke (width 0) (type default) (color 0 0 0 0)) (fill (type none)))
      (polyline (pts (xy 0 0) (xy 0 2.54)) (stroke (width 0) (type default) (color 0 0 0 0)) (fill (type none)))
      (polyline (pts (xy 0 2.54) (xy 0.762 1.27)) (stroke (width 0) (type default) (color 0 0 0 0)) (fill (type none))))
    (symbol "{n}_1_1"
      (pin power_in line (at 0 0 90) (length 0) hide (name "{n}" (effects (font (size 1.27 1.27)))) (number "1" (effects (font (size 1.27 1.27)))))))
'''


def ensure_generic_lib():
    path = os.path.join(LIBDIR, 'btstep_generic.kicad_sym')
    text = open(path).read()
    if '@@RAILS@@' in text:
        text = text.replace('@@RAILS@@', ''.join(RAIL_TMPL.format(n=n) for n in RAILS))
        open(path, 'w').write(text)
    missing = [n for n in RAILS if f'(symbol "{n}" (power)' not in text]
    if missing:      # battery variant: rails added after the library was first built go in before the closing bracket
        end = text.rstrip().rfind(')')
        text = text[:end] + ''.join(RAIL_TMPL.format(n=n) for n in missing) + ')\n'
        open(path, 'w').write(text)
    return path


# easyeda2kicad types the USBLC6 ESD pins as inputs, which ERC then wants driven; they are passive.
PIN_TYPE_OVERRIDES = {'btstep:USBLC6-2SC6': 'passive'}


def load_libs():
    libs = {}
    for nick, fname in (('btstep', 'btstep.kicad_sym'), ('btstep_generic', None)):
        path = ensure_generic_lib() if fname is None else os.path.join(LIBDIR, fname)
        lib = SymbolLib.from_file(path)
        changed = False
        for s in lib.symbols:
            lib_id = f'{nick}:{s.entryName}'
            for u in s.units:
                for p in u.pins:
                    # easyeda2kicad leaves most pins 'unspecified', which ERC flags on every connection
                    want = PIN_TYPE_OVERRIDES.get(lib_id) or ('passive' if p.electricalType == 'unspecified' else None)
                    if want and p.electricalType != want:
                        p.electricalType = want
                        changed = True
            libs[lib_id] = s
        if changed:
            lib.to_file(path)   # keep the library in step with the embedded copies
    return libs


# --------------------------------------------------------------------------- footprints
FP = {
    'R0402': 'Resistor_SMD:R_0402_1005Metric',
    'R0603': 'Resistor_SMD:R_0603_1608Metric',
    'C0402': 'Capacitor_SMD:C_0402_1005Metric',
    'C0603': 'Capacitor_SMD:C_0603_1608Metric',
    'C0805': 'Capacitor_SMD:C_0805_2012Metric',
    'C1206': 'Capacitor_SMD:C_1206_3216Metric',
}

# JLCPCB parts for passives, looked up 2026-11-23 (B = Basic, E = Extended, P = preferred Extended)
PASSIVE_LCSC = {
    ('10k', 'R0402'): 'C25744', ('10k 1%', 'R0402'): 'C25744',          # B
    ('4k7', 'R0402'): 'C25900', ('100k', 'R0402'): 'C25741', ('100k 1%', 'R0402'): 'C25741',  # B
    ('120k 1%', 'R0402'): 'C25750',                                       # P
    ('31.6k 1%', 'R0402'): 'C11463', ('187k 1%', 'R0402'): 'C25761',      # E
    ('1.33k 1%', 'R0402'): 'C276261', ('1.1k 1%', 'R0402'): 'C25860',     # E
    ('470', 'R0402'): 'C25117', ('100', 'R0402'): 'C25076', ('15k 1%', 'R0402'): 'C25756', ('1k', 'R0402'): 'C11702',  # B
    ('22k', 'R0603'): 'C31850',                                           # B
    ('10n', 'C0402'): 'C15195', ('100n', 'C0402'): 'C1525', ('220p', 'C0402'): 'C1530',     # B
    ('330p', 'C0402'): 'C13533',                                          # P (C0G)
    ('1u', 'C0402'): 'C52923', ('1u/16V', 'C0402'): 'C52923',            # B (25 V)
    ('2u2', 'C0402'): 'C12530',                                           # B (6.3 V X5R)
    ('1u/50V', 'C0603'): 'C15849', ('22n/50V', 'C0603'): 'C21122',       # B
    ('100n/50V', 'C0603'): 'C1591',                                       # E
    ('22u/10V', 'C0805'): 'C45783', ('10u/50V', 'C1206'): 'C13585',      # B (22 uF part is 25 V)
    # battery variant, looked up 2026-11-25
    ('22u/25V', 'C0805'): 'C45783', ('10u/50V', 'C0805'): 'C440198',     # B (GRM21BR61H106KE43L)
    ('100n/50V', 'C0402'): 'C307331',                                    # B (CL05B104KB54PNC, X7R)
    ('4u7/16V', 'C0603'): 'C19666', ('47n', 'C0402'): 'C272875',         # B, E (50 V X7R)
    ('10.5k 1%', 'R0402'): 'C25850', ('5.23k 1%', 'R0402'): 'C25907', ('30.1k 1%', 'R0402'): 'C29402',   # E
    ('NTC 10k B3380', 'R0402'): 'C77131',                                # E (Murata NCP15XH103F03RC)
}

# LCSC symbols (entry names as created by easyeda2kicad)
S_ESP = 'btstep:ESP32-S3-MINI-1U-N8'
S_TMC = 'btstep:TMC5240ATJ+T'
S_PD = 'btstep:CH224Q_C46061833'
S_ENC = 'btstep:MT6701CT-STD-R'
S_BUCK = 'btstep:TPS62933DRLR'
S_EFUSE = 'btstep:TPS259470ARPWR'
S_ESD = 'btstep:USBLC6-2SC6'
S_USBC = 'btstep:TYPE-C-31-M-12'
S_TVS = 'btstep:SMBJ22A_C224015'
S_BULK = 'btstep:EEHZA1V470P'
S_IND = 'btstep:WPN4020H4R7MT'
S_JPH = 'btstep:S4B-PH-SM4-K-TB'
S_JSH = 'btstep:SM03B-SRSS-TB'
S_LED = 'btstep:XL-1615RGBC-RF'
S_SW = 'btstep:TS-1088-AR02016'
# battery variant
S_CHG = 'btstep:BQ25798RQMR'
S_JBAT = 'btstep:S2B-PH-SM4-TB'
S_NFET = 'btstep:AO3400A'
S_SCH = 'btstep:BAT54WS-7-F'
S_LEDG = 'btstep:LTST-C190KGKT'
S_R = 'btstep_generic:R'
S_C = 'btstep_generic:C'
S_FLAG = 'btstep_generic:PWR_FLAG'


# --------------------------------------------------------------------------- sheet builder
class Sheet:
    def __init__(self, libs):
        self.libs = libs
        self.sch = Schematic.create_new()
        self.sch.uuid = uid()
        self.sch.paper = PageSettings(paperSize='A1')    # battery variant: one size up, the battery block sits below the base blocks
        self.sch.titleBlock = TitleBlock(
            title='BT-Step main board, battery variant', date='2026-11-25', revision='0.2-bat',
            company='bt-step',
            comments={1: 'ESP32-S3 + TMC5240 + MT6701, USB-C PD in, 20 V chain out, BQ25798 charger + 2-4 cell pack',
                      2: 'Generated by hardware/kicad-battery/gen/gen_schematic.py - edit the generator, not this file'})
        self.used = {}
        self.refs = set()
        self.pwr_n = 0
        self.flag_n = 0
        self.conn = defaultdict(list)   # net -> [(ref, pin)]
        self.parts = []                 # (ref, value, lib_id, fp, lcsc, dnp)
        self.notes = {}                 # ref -> hidden 'Note' field text

    # -- helpers
    def _font(self, size=1.27):
        return Font(height=size, width=size)

    def _effects(self, hide=False, just=None, size=1.27):
        return Effects(font=self._font(size), justify=Justify(horizontally=just) if just else Justify(), hide=hide)

    def _instance(self, ref, symuuid, value, fp):
        self.sch.symbolInstances.append(SymbolInstance(
            path=f'/{symuuid}', reference=ref, unit=1, value=value, footprint=fp or ''))

    def _use(self, lib_id):
        if lib_id not in self.libs:
            raise KeyError(f'symbol {lib_id} not in libraries')
        if lib_id not in self.used:
            s = copy.deepcopy(self.libs[lib_id])
            s.libraryNickname = lib_id.split(':')[0]
            self.used[lib_id] = s
            self.sch.libSymbols.append(s)
        return self.libs[lib_id]

    @staticmethod
    def _pins(sym):
        return {p.number: p for u in sym.units for p in u.pins}

    @staticmethod
    def _outward(angle):
        a = int(round(angle or 0)) % 360
        return {0: 'L', 180: 'R', 90: 'D', 270: 'U'}[a]

    def _power(self, net, x, y, side):
        self.pwr_n += 1
        ref = f'#PWR{self.pwr_n:03d}'
        lib_id = f'btstep_generic:{net}'
        self._use(lib_id)
        # rotation so the symbol body points away from the pin (checked in the PDF render)
        if net == 'GND':
            rot = {'D': 0, 'U': 180, 'R': 90, 'L': 270}[side]
        else:
            rot = {'U': 0, 'D': 180, 'L': 90, 'R': 270}[side]
        hide_value = net == 'GND' and side in ('L', 'R')   # the ground shape says it; avoids text pile-ups
        su = uid()
        if side in ('U', 'D'):
            off = 3.81 if net == 'GND' else 3.556
            vpos = Position(x, snap(y + (off if side == 'D' else -off)), 0)
        else:
            # field angle 90 on a 90/270-rotated symbol reads horizontally; centre it past the arrow
            reach = 3.3 + 0.75 * len(net)
            vpos = Position(round(x + (reach if side == 'R' else -reach), 3), y, 90)
        props = [
            Property('Reference', ref, 0, Position(x, y, 0), self._effects(hide=True)),
            Property('Value', net, 1, vpos, self._effects(hide=hide_value)),
            Property('Footprint', '', 2, Position(x, y, 0), self._effects(hide=True)),
            Property('Datasheet', '', 3, Position(x, y, 0), self._effects(hide=True)),
        ]
        self.sch.schematicSymbols.append(SchematicSymbol(
            libraryNickname='btstep_generic', entryName=net, position=Position(x, y, rot),
            unit=1, inBom=True, onBoard=True, uuid=su, properties=props, pins={'1': uid()}))
        self._instance(ref, su, net, '')

    def flag(self, net, x, y):
        """PWR_FLAG with its net attached below it."""
        self.flag_n += 1
        ref = f'#FLG{self.flag_n:02d}'
        self._use(S_FLAG)
        x, y = snap(x), snap(y)
        su = uid()
        props = [
            Property('Reference', ref, 0, Position(x, y - 1.905, 0), self._effects(hide=True)),
            Property('Value', 'PWR_FLAG', 1, Position(x, y - 3.81, 0), self._effects()),
            Property('Footprint', '', 2, Position(x, y, 0), self._effects(hide=True)),
            Property('Datasheet', '~', 3, Position(x, y, 0), self._effects(hide=True)),
        ]
        self.sch.schematicSymbols.append(SchematicSymbol(
            libraryNickname='btstep_generic', entryName='PWR_FLAG', position=Position(x, y, 0),
            unit=1, inBom=True, onBoard=True, uuid=su, properties=props, pins={'1': uid()}))
        self._instance(ref, su, 'PWR_FLAG', '')
        self._attach(net, x, y, 'D')
        self.conn[net].append((ref, '1'))

    def _attach(self, net, x, y, side):
        if net in POWER_NETS:
            self._power(net, x, y, side)
        else:
            ang = {'L': 180, 'R': 0, 'U': 90, 'D': 270}[side]
            just = 'right' if ang in (180, 270) else 'left'
            self.sch.labels.append(LocalLabel(text=net, position=Position(x, y, ang),
                                              effects=self._effects(just=just), uuid=uid()))

    def text(self, s, x, y, size=1.5):
        self.sch.texts.append(Text(text=s, position=Position(snap(x), snap(y), 0),
                                   effects=self._effects(just='left', size=size), uuid=uid()))

    def place(self, ref, lib_id, value, x, y, nets, fp=None, lcsc=None, dnp=False, note=None):
        if ref in self.refs:
            raise ValueError(f'duplicate ref {ref}')
        self.refs.add(ref)
        sym = self._use(lib_id)
        pins = self._pins(sym)
        missing = set(pins) - set(nets)
        extra = set(nets) - set(pins)
        if missing or extra:
            raise ValueError(f'{ref} ({lib_id}): unassigned pins {sorted(missing)}, unknown pins {sorted(extra)}')
        x, y = snap(x), snap(y)
        su = uid()
        if fp is None:
            fp = next((p.value for p in sym.properties if p.key == 'Footprint'), '')
        two_pin_vertical = lib_id in (S_R, S_C)
        props = []
        for pid, key, val in ((0, 'Reference', ref), (1, 'Value', value), (2, 'Footprint', fp), (3, 'Datasheet', '~')):
            if two_pin_vertical:
                pos = {0: (x + 2.54, y - 1.27), 1: (x + 2.54, y + 1.27)}.get(pid, (x, y))
                eff = self._effects(hide=pid > 1, just='left')
            else:
                lp = next((p for p in sym.properties if p.key == key), None)
                px, py = (lp.position.X, lp.position.Y) if lp else (0, 0)
                pos = (x + px, y - py)
                eff = self._effects(hide=pid > 1)
            props.append(Property(key, val, pid, Position(snap(pos[0]), snap(pos[1]), 0), eff))
        if lcsc:
            props.append(Property('LCSC', lcsc, 4, Position(x, y, 0), self._effects(hide=True)))
        if note:
            props.append(Property('Note', note, 5, Position(x, y, 0), self._effects(hide=True)))
        self.sch.schematicSymbols.append(SchematicSymbol(
            libraryNickname=lib_id.split(':')[0], entryName=lib_id.split(':')[1],
            position=Position(x, y, 0), unit=1, inBom=True, onBoard=True, dnp=dnp or None,
            uuid=su, properties=props, pins={n: uid() for n in pins}))
        self._instance(ref, su, value, fp)
        self.parts.append((ref, value, lib_id, fp, lcsc or '', dnp))
        if note:
            self.notes[ref] = note
        for num, p in pins.items():
            net = nets[num]
            ax, ay = snap(x + p.position.X), snap(y - p.position.Y)
            side = self._outward(p.position.angle)
            if net == 'NC':
                self.sch.noConnects.append(NoConnect(position=Position(ax, ay), uuid=uid()))
            else:
                self._attach(net, ax, ay, side)
                self.conn[net].append((ref, num))

    # convenience for 2-pin passives: nets = (pin1, pin2)
    def R(self, ref, value, x, y, n1, n2, fp='R0402', **kw):
        kw.setdefault('lcsc', PASSIVE_LCSC[(value, fp)])
        self.place(ref, S_R, value, x, y, {'1': n1, '2': n2}, fp=FP[fp], **kw)

    def C(self, ref, value, x, y, n1, n2, fp='C0402', **kw):
        kw.setdefault('lcsc', PASSIVE_LCSC[(value, fp)])
        self.place(ref, S_C, value, x, y, {'1': n1, '2': n2}, fp=FP[fp], **kw)

    def row(self, x0, y, items, dx=15.24):
        for i, it in enumerate(items):
            kind, ref, val, n1, n2, *rest = it
            kw = {}
            for r in rest:                      # a footprint key, or a dict of extra arguments such as {'dnp': True}
                kw.update(r if isinstance(r, dict) else {'fp': r})
            getattr(self, kind)(ref, val, x0 + i * dx, y, n1, n2, **kw)

    def check(self):
        bad = {n: c for n, c in self.conn.items() if len(c) < 2}
        return bad


# --------------------------------------------------------------------------- the circuit
def build(sh):
    gnd = 'GND'

    # ===== USB-C IN, ESD, PD sink, VBUS TVS & sense ==========================================
    sh.text('USB-C IN  ·  PD sink (requests 20 V)  ·  ESD  ·  VBUS sense', 20, 25, 2.0)
    usb_gnd = {k: gnd for k in ('1', '2', '3', '4', 'A1B12', 'B1A12')}
    sh.place('J1', S_USBC, 'USB-C IN', 45, 70, {**usb_gnd,
             'A4B9': 'VBUS_IN', 'B4A9': 'VBUS_IN', 'A5': 'CC1_IN', 'B5': 'CC2_IN',
             'A6': 'USB_DP', 'B6': 'USB_DP', 'A7': 'USB_DN', 'B7': 'USB_DN', 'A8': 'NC', 'B8': 'NC'},
             lcsc='C165948')
    sh.place('U8', S_ESD, 'USBLC6-2SC6', 125, 50, {
             '1': 'USB_DP', '2': gnd, '3': 'USB_DN', '4': 'USB_DN', '5': '+3V3', '6': 'USB_DP'},
             lcsc='C7519')
    sh.place('U4', S_PD, 'CH224Q', 125, 90, {
             '1': 'VBUS_IN', '8': 'VBUS_IN', '6': 'CC1_IN', '7': 'CC2_IN', '4': 'NC', '5': 'NC',   # CC pins are interchangeable
             '9': 'PD_CFG1', '2': 'I2C_SCL', '3': 'I2C_SDA', '10': 'PD_PGn', '11': gnd},
             lcsc='C46061833', note='CFG1 120k = 20 V request, I2C enabled (addr 0x22)')
    sh.place('D1', S_TVS, 'SMBJ22A', 60, 110, {'1': 'VBUS_IN', '2': gnd}, lcsc='C224015')
    sh.row(25, 135, [
        ('C', 'C1', '1u/50V', 'VBUS_IN', gnd, 'C0603'),
        ('R', 'R1', '120k 1%', 'PD_CFG1', gnd),
        ('R', 'R5', '100k 1%', 'VBUS_IN', 'VBUS_SNS'),
        ('R', 'R6', '10k 1%', 'VBUS_SNS', gnd),
        ('C', 'C2', '10n', 'VBUS_SNS', gnd),
    ])

    # ===== 3V3 buck ===========================================================================
    # battery variant: the buck runs from VSYS (charger output), so +3V3 is there on USB or on battery
    sh.text('3V3 buck from VSYS  ·  TPS62933, 500 kHz (RT open), EN open = enabled', 20, 160, 2.0)
    sh.place('U5', S_BUCK, 'TPS62933DRLR', 60, 180, {
             '1': 'NC', '2': 'NC', '3': 'VSYS', '4': gnd, '5': 'BUCK_SW', '6': 'BUCK_BST',
             '7': 'BUCK_SS', '8': 'BUCK_FB'}, lcsc='C3200405')
    sh.place('L1', S_IND, '4.7uH', 120, 180, {'1': 'BUCK_SW', '2': '+3V3'}, lcsc='C98363')
    sh.row(25, 205, [
        ('C', 'C3', '10u/50V', 'VSYS', gnd, 'C1206'),
        ('C', 'C4', '100n/50V', 'VSYS', gnd, 'C0603'),
        ('C', 'C5', '100n', 'BUCK_BST', 'BUCK_SW'),
        ('C', 'C6', '10n', 'BUCK_SS', gnd),
        ('R', 'R7', '31.6k 1%', '+3V3', 'BUCK_FB'),
        ('R', 'R8', '10k 1%', 'BUCK_FB', gnd),
        ('C', 'C7', '22u/10V', '+3V3', gnd, 'C0805'),
        ('C', 'C8', '22u/10V', '+3V3', gnd, 'C0805'),
    ])

    # ===== VMOT eFuse =========================================================================
    # battery variant: the motor eFuse is fed from VSYS (pack voltage, or the charger's regulated output on USB)
    sh.text('Motor rail from VSYS  ·  TPS259470 eFuse: 2.5 A limit, soft-start, reverse blocking (keeps braking energy off the charger)', 20, 230, 2.0)
    sh.place('U6', S_EFUSE, 'TPS259470ARPWR', 70, 250, {
             '1': 'VMOT_EN', '2': 'VMOT_OVLO', '3': 'NC', '4': 'VMOT_FLTn', '5': 'VSYS',
             '6': 'VMOT', '7': 'VMOT_DVDT', '8': gnd, '9': 'VMOT_ILM', '10': 'NC'}, lcsc='C3662799')
    sh.place('D2', S_TVS, 'SMBJ22A', 140, 245, {'1': 'VMOT', '2': gnd}, lcsc='C224015')
    sh.place('C10', S_BULK, '47u/35V polymer', 140, 260, {'1': 'VMOT', '2': gnd}, lcsc='C178639')
    sh.row(25, 280, [
        ('R', 'R9', '100k', 'VMOT_EN', gnd),
        ('R', 'R10', '187k 1%', 'VSYS', 'VMOT_OVLO'),
        ('R', 'R11', '10k 1%', 'VMOT_OVLO', gnd),
        ('C', 'C9', '330p', 'VMOT_DVDT', gnd),
        ('R', 'R13', '1.33k 1%', 'VMOT_ILM', gnd),
        ('R', 'R14', '100k 1%', 'VMOT', 'VMOT_SNS'),
        ('R', 'R15', '10k 1%', 'VMOT_SNS', gnd),
        ('C', 'C11', '10n', 'VMOT_SNS', gnd),
    ])

    # ===== USB-C OUT (chain) ==================================================================
    sh.text('USB-C OUT (chain, BT-Step units only)  ·  TPS259470: 3 A limit, OVLO 23.6 V  ·  Rp 3 A on CC', 20, 305, 2.0)
    sh.place('U7', S_EFUSE, 'TPS259470ARPWR', 70, 325, {
             '1': 'OUT_EN', '2': 'OUT_OVLO', '3': 'NC', '4': 'OUT_FLTn', '5': 'VBUS_IN',
             '6': 'VBUS_OUT', '7': 'OUT_DVDT', '8': gnd, '9': 'OUT_ILM', '10': 'NC'}, lcsc='C3662799')
    sh.place('J2', S_USBC, 'USB-C OUT', 150, 325, {**usb_gnd,
             'A4B9': 'VBUS_OUT', 'B4A9': 'VBUS_OUT', 'A5': 'OUT_CC1', 'B5': 'OUT_CC2',
             'A6': 'NC', 'B6': 'NC', 'A7': 'NC', 'B7': 'NC', 'A8': 'NC', 'B8': 'NC'}, lcsc='C165948')
    sh.row(25, 360, [
        ('R', 'R32', '4k7', 'OUT_EN', gnd),          # 4k7, not 100k: GPIO39 (MTCK) pulls up ~45k after reset
        ('R', 'R33', '187k 1%', 'VBUS_IN', 'OUT_OVLO'),
        ('R', 'R34', '10k 1%', 'OUT_OVLO', gnd),
        ('C', 'C24', '220p', 'OUT_DVDT', gnd),
        ('R', 'R36', '1.1k 1%', 'OUT_ILM', gnd),
        ('C', 'C25', '1u/50V', 'VBUS_OUT', gnd, 'C0603'),
    ])
    sh.row(25, 390, [
        ('R', 'R41', '22k', 'VBUS_OUT', gnd, 'R0603'),
        ('R', 'R37', '4k7', '+3V3', 'OUT_CC1'),
        ('R', 'R38', '4k7', '+3V3', 'OUT_CC2'),
        ('R', 'R39', '10k', 'OUT_CC1', 'OUT_CC1_SNS'),
        ('R', 'R40', '10k', 'OUT_CC2', 'OUT_CC2_SNS'),
    ])

    # ===== ESP32-S3 ===========================================================================
    sh.text('ESP32-S3-MINI-1U-N8  ·  u.FL to FPC antenna in lid', 220, 25, 2.0)
    esp = {str(n): gnd for n in [1, 2, 42, 43] + list(range(46, 66))}
    esp.update({
        '3': '+3V3', '45': 'ESP_EN',
        # left column (ADC1): analog sense, I2C + PG for the CH224Q beside it
        '4': 'BTN_BOOT', '5': 'VBUS_SNS', '6': 'VMOT_SNS', '7': 'NC', '8': 'OUT_CC1_SNS', '9': 'OUT_CC2_SNS',
        # battery variant: GPIO6/7/8 = charger I2C (own bus) and interrupt
        '10': 'CHG_SDA', '11': 'CHG_SCL', '12': 'CHG_INTn', '13': 'I2C_SDA', '14': 'I2C_SCL', '15': 'PD_PGn',
        # bottom row: VMOT eFuse, then two buses that wrap round the TMC5240 without crossing
        '16': 'VMOT_EN', '17': 'VMOT_FLTn', '18': 'NC',
        '19': 'TMC_OV', '20': 'TMC_DIAG1', '21': 'TMC_DIAG0', '22': 'TMC_DRV_ENN',
        '23': 'USB_DN', '24': 'USB_DP',
        '25': 'AUX_IN', '26': 'SPI_MISO', '27': 'SPI_MOSI', '28': 'SPI_SCK', '29': 'TMC_CSN', '30': 'TMC_SLEEPN',
        # right column: encoder, OUT eFuse, LED
        # battery variant: GPIO35 / 43 (TXD0) / 45 / 46 drive the four battery-level LEDs, active high to ground.
        # GPIO45 and GPIO46 are strapping pins that must read low at reset: an LED to ground keeps them low.
        '31': 'BAT_LED1', '32': 'ENC_CSN', '33': 'ENC_CLK', '34': 'ENC_DO', '35': 'OUT_EN',
        '36': 'LED_R', '37': 'LED_G', '38': 'LED_B', '39': 'BAT_LED2', '40': 'OUT_FLTn', '41': 'BAT_LED3',
        '44': 'BAT_LED4',
    })
    sh.place('U1', S_ESP, 'ESP32-S3-MINI-1U-N8', 290, 95, esp, lcsc='C2980299')
    sh.row(225, 160, [
        ('C', 'C21', '22u/10V', '+3V3', gnd, 'C0805'),
        ('C', 'C22', '100n', '+3V3', gnd),
        ('R', 'R27', '10k', '+3V3', 'ESP_EN'),
        ('C', 'C23', '1u', 'ESP_EN', gnd),
    ])
    # battery variant: the button pulls the charger's QON pin low directly (wakes it from ship mode) and GPIO0
    # through a Schottky diode, so QON's own pull-up never feeds the ESP32 while +3V3 is off.
    sh.place('SW1', S_SW, 'BOOT / pair / wake', 330, 160, {'1': 'CHG_QON', '2': gnd}, lcsc='C720477')
    sh.place('D3', S_SCH, 'BAT54WS', 330, 140, {'2': 'BTN_BOOT', '1': 'CHG_QON'}, lcsc='C124205',
             note='anode GPIO0, cathode button/QON')
    sh.place('LED1', S_LED, 'RGB CA', 260, 190, {'2': '+3V3', '1': 'LED_RK', '4': 'LED_GK', '3': 'LED_BK'},
             lcsc='C965840')
    sh.row(300, 190, [
        ('R', 'R29', '470', 'LED_RK', 'LED_R'),
        ('R', 'R30', '100', 'LED_GK', 'LED_G'),
        ('R', 'R31', '100', 'LED_BK', 'LED_B'),
    ])

    # ===== TMC5240 ============================================================================
    sh.text('TMC5240 driver + motion controller  ·  SPI mode (UART_EN=0), internal clock (CLK=GND)', 400, 25, 2.0)
    sh.place('U2', S_TMC, 'TMC5240ATJ+T', 470, 75, {
        '1': 'TMC_IREF', '2': gnd, '3': 'TMC_1V8', '4': gnd, '5': '+3V3', '6': gnd, '7': gnd, '8': gnd,
        '9': 'TMC_DRV_ENN', '10': gnd, '11': 'TMC_DIAG0', '12': 'TMC_DIAG1', '13': 'TMC_OV',
        '14': 'TMC_CPI', '15': 'TMC_CPO', '16': 'TMC_VCP', '17': 'VMOT', '20': 'VMOT', '21': 'VMOT',
        '24': 'VMOT', '18': 'MOT_B1', '19': 'MOT_B2', '22': 'MOT_A2', '23': 'MOT_A1',
        '25': 'TMC_SLEEPN', '26': 'TMC_CSN', '27': 'SPI_SCK', '28': 'SPI_MOSI', '29': 'SPI_MISO',
        '30': gnd, '31': 'AUX_IN', '32': gnd, '33': gnd}, lcsc='C7494373',
        note='IREF 15k: CURRENT_RANGE 3A -> ~2.4 A peak full scale (verify KIFS in datasheet)')
    # battery variant: J3's solder tabs are grounded so ground vias may sit under them (charger parts are below)
    sh.place('J3', S_JPH, 'MOTOR', 555, 75, {'1': 'MOT_B1', '2': 'MOT_B2', '3': 'MOT_A2', '4': 'MOT_A1',
                                            '5': gnd, '6': gnd}, lcsc='C265332')
    sh.row(405, 120, [
        ('R', 'R16', '15k 1%', 'TMC_IREF', gnd),
        ('C', 'C12', '2u2', 'TMC_1V8', gnd),         # datasheet: 2.2 uF or larger on VDD1V8
        ('C', 'C13', '100n', '+3V3', gnd),
        ('R', 'R17', '10k', '+3V3', 'TMC_DRV_ENN'),
        # battery variant: R21 (SLEEPN pull-up, not fitted on the base board) is left out; its pads made room
        ('C', 'C14', '22n/50V', 'TMC_CPI', 'TMC_CPO', 'C0603'),
        ('C', 'C15', '1u/16V', 'TMC_VCP', 'VMOT'),
    ], dx=15.24)
    sh.row(405, 150, [
        ('C', 'C16', '100n/50V', 'VMOT', gnd, 'C0603'),
        ('C', 'C17', '100n/50V', 'VMOT', gnd, 'C0603'),
        ('C', 'C18', '1u/50V', 'VMOT', gnd, 'C0603'),
        ('C', 'C19', '1u/50V', 'VMOT', gnd, 'C0603'),
        ('R', 'R23', '1k', 'AUX_RAW', 'AUX_IN'),
        ('R', 'R24', '10k', '+3V3', 'AUX_IN'),
    ])
    sh.place('J4', S_JSH, 'AUX (endstop)', 555, 150, {'1': '+3V3', '2': 'AUX_RAW', '3': gnd, '4': 'NC', '5': 'NC'},
             lcsc='C160403')

    # ===== MT6701 =============================================================================
    sh.text('MT6701 encoder (PCB underside, centred on shaft)  ·  SSI mode (MODE=VDD)', 400, 185, 2.0)
    sh.place('U3', S_ENC, 'MT6701CT-STD-R', 460, 205, {
             '1': '+3V3', '2': '+3V3', '3': 'NC', '4': gnd, '5': 'NC', '6': 'ENC_DO', '7': 'ENC_CLK',
             '8': 'ENC_CSN'}, lcsc='C3003196')
    sh.row(405, 230, [
        ('C', 'C20', '100n', '+3V3', gnd),
    ])

    # ===== battery variant: charger, power path, battery connector, level LEDs ================
    sh.text('BATTERY VARIANT  ·  BQ25798 buck-boost charger + power path (1.5 MHz, 1 uH)  ·  pack on J5 through ship FET Q1  ·  '
            'cell count set by R50', 20, 430, 2.0)
    sh.place('U9', S_CHG, 'BQ25798RQMR', 90, 485, {
        '1': 'NC',                                      # STAT: not used (the level LEDs show charging)
        '2': 'VBUS_IN', '3': 'VBUS_IN', '8': 'VBUS_IN', '9': 'VBUS_IN',     # single input: VAC1 = VAC2 = VBUS
        '10': gnd, '11': gnd,                           # ACDRV1/2 to ground: no input FETs (datasheet 7.3.5.2)
        '4': 'CHG_BTST1', '28': 'CHG_SW1', '29': 'CHG_PMID',
        '19': 'CHG_BTST2', '26': 'CHG_SW2', '25': 'VSYS', '27': gnd,
        '5': 'CHG_REGN',
        '6': 'CHG_DPDM', '7': 'CHG_DPDM',               # D+ tied to D-: detected as a 3.25 A adapter, then ILIM_HIZ clamps
        '12': 'CHG_QON', '13': gnd,                     # CE low: charging allowed, firmware gates it with EN_CHG
        '14': 'CHG_SCL', '15': 'CHG_SDA', '21': 'CHG_INTn',
        '16': 'CHG_TS', '17': 'CHG_ILIM', '20': 'CHG_PROG',
        '18': 'CHG_BATP', '22': 'VBAT', '23': 'VBAT', '24': 'CHG_SDRV',
    }, lcsc='C2876593', note='I2C 0x6B. PROG 10.5k = 3 cells, 1.5 MHz. ILIM_HIZ 120k/100k = 1.6 A input clamp until firmware lifts it')
    sh.place('L2', S_IND, '1uH', 190, 455, {'1': 'CHG_SW1', '2': 'CHG_SW2'}, lcsc='C98359',
             note='Sunlord WPN4020H1R0MT: 26 mOhm, 5.8 A rated, 8.7 A saturation')
    sh.place('Q1', S_NFET, 'AO3400A', 190, 485, {'1': 'CHG_SDRV', '2': 'VBAT', '3': 'VBAT_PACK'}, lcsc='C20917',
             note='ship FET: source to charger BAT, drain to pack +')
    sh.place('J5', S_JBAT, 'BATTERY', 190, 515, {'1': gnd, '2': 'VBAT_PACK', '3': gnd, '4': gnd}, lcsc='C295747',
             note='pin 1 = pack -, pin 2 = pack + (pin 2 sits over the charger BAT pins). Check the pack lead polarity '
                  'before plugging in. Solder tabs grounded')
    sh.row(25, 545, [
        ('C', 'C30', '10u/50V', 'VBUS_IN', gnd, 'C0805'),
        ('C', 'C31', '100n/50V', 'VBUS_IN', gnd, 'C0402'),
        ('C', 'C32', '100n/50V', 'CHG_PMID', gnd, 'C0402'),
        ('C', 'C33', '10u/50V', 'CHG_PMID', gnd, 'C0805'),
        ('C', 'C34', '10u/50V', 'CHG_PMID', gnd, 'C0805'),
        ('C', 'C35', '10u/50V', 'CHG_PMID', gnd, 'C0805'),
        ('C', 'C36', '100n/50V', 'VSYS', gnd, 'C0402'),
        ('C', 'C37', '22u/25V', 'VSYS', gnd, 'C0805'),
        ('C', 'C38', '22u/25V', 'VSYS', gnd, 'C0805'),
        ('C', 'C39', '22u/25V', 'VBAT', gnd, 'C0805'),
    ])
    sh.row(25, 570, [
        ('C', 'C40', '4u7/16V', 'CHG_REGN', gnd, 'C0603'),
        ('C', 'C41', '47n', 'CHG_BTST1', 'CHG_SW1'),
        ('C', 'C42', '47n', 'CHG_BTST2', 'CHG_SW2'),
        ('R', 'R50', '10.5k 1%', 'CHG_PROG', gnd),              # 6.04k = 2 cells, 17.4k = 4 cells (both 1.5 MHz)
        ('R', 'R51', '120k 1%', 'CHG_REGN', 'CHG_ILIM'),
        ('R', 'R52', '100k 1%', 'CHG_ILIM', gnd),
        ('R', 'R53', '5.23k 1%', 'CHG_REGN', 'CHG_TS'),
        ('R', 'R54', '30.1k 1%', 'CHG_TS', gnd),
        ('R', 'RT1', 'NTC 10k B3380', 'CHG_TS', gnd),
        ('R', 'R55', '100', 'VBAT_PACK', 'CHG_BATP'),
    ])
    sh.row(250, 545, [
        ('R', 'R56', '10k', '+3V3', 'CHG_SDA'),
        ('R', 'R57', '10k', '+3V3', 'CHG_SCL'),
        ('R', 'R58', '10k', '+3V3', 'CHG_INTn'),
    ])
    sh.row(250, 480, [('R', f'R{60 + i}', '1k', f'BAT_LED{i + 1}', f'BAT_LED{i + 1}A') for i in range(4)], dx=40)
    for i in range(4):
        sh.place(f'LED{i + 2}', S_LEDG, f'BAT {25 * (i + 1)}%', 255 + i * 40, 510,
                 {'2': f'BAT_LED{i + 1}A', '1': gnd}, lcsc='C125094')

    # ===== power flags & notes ================================================================
    for i, net in enumerate(POWER_NETS):
        sh.flag(net, 230 + i * 20, 240)
    notes = [
        'NOTES',
        '1. VBUS_IN: 5 V until PD negotiates 20 V. Firmware enables VMOT (U6) only when VBUS_SNS shows >= 18 V.',
        '2. Chained units get 20 V from the upstream OUT port with no PD; CH224Q PG stays high there, use VBUS_SNS.',
        '3. OUT (U7) is off by default; firmware enables it only after OUT_CC1/2_SNS see a sink (Rd, ~1.7 V).',
        '4. OUT port puts 20 V on any attached sink: BT-Step units only. Label it on the case.',
        '5. ADC dividers 100k/10k: 21 V -> 1.91 V. All analog sensing on ADC1 (works with Wi-Fi active).',
        '6. TMC5240: UART_EN=0 selects SPI; CLK=GND internal clock; ENC inputs unused (MT6701 SOP-8 is SSI-only).',
        '7. IREF 15k caps full scale near the 17HS4401 rating; set CURRENT_RANGE/GLOBALSCALER/IRUN in firmware.',
        '8. MT6701 magnet: diametric NdFeB 8 x 2.5 mm, air gap <= 2.0 mm, sensor centred on shaft axis (+-0.3 mm).',
        '9. TVS SMBJ22A both rails: breakdown 24.4 V min keeps the eFuse (28 V abs max) protected for small surges.',
        '10. CH224Q DP/DM left open (PD only). ESP32 USB D+/D- on IN port for flashing/debug.',
        '12. J3 order follows the TMC5240 pin order: 1-2 = coil B, 3-4 = coil A. If the motor runs backwards, set the shaft bit.',
        '13. No external I2C pull-ups: the CH224Q has ~10k pull-ups on CFG2/SCL and CFG3/SDA (datasheet RPUFB). Use 100 kHz.',
        '14. No pull-up on TMC_CSN: firmware must drive it high before enabling SPI (DRV_ENN is pulled up, so the driver stays off).',
        '11. No external pull-ups on PD_PGn, VMOT_FLTn, OUT_FLTn, TMC_DIAG0/1, TMC_OV, ENC_CSN, BTN_BOOT: enable ESP32 internal pull-ups.',
    ]
    for i, line in enumerate(notes):
        sh.text(line, 220, 280 + i * 6, 1.6 if i else 2.0)
    bat_notes = [
        'BATTERY VARIANT NOTES',
        'B1. Power path: VBUS_IN -> BQ25798 -> VSYS -> 3V3 buck (U5) and motor eFuse (U6). VMOT is pack voltage, not 20 V.',
        'B2. Pack: 2 to 4 Li-ion cells in series WITH its own protection board (over/under-voltage, short circuit, balancing).',
        'B3. R50 sets the cell count at power-up: 6.04k = 2S, 10.5k = 3S (fitted), 17.4k = 4S. All at 1.5 MHz with the 1 uH inductor.',
        'B4. Charge current defaults to 1 A. Input current is clamped to about 1.6 A by R51/R52 until firmware clears EN_EXTILIM.',
        'B5. Q1 is the ship FET: in ship mode the pack is disconnected. Plugging in USB or holding SW1 for 1 s reconnects it.',
        'B6. RT1 measures the board beside the battery connector, not the pack. Firmware may set TS_IGNORE if the pack sits elsewhere.',
        'B7. Charger I2C is its own bus (GPIO6/7) with pull-ups to +3V3: the CH224Q, which pulls up the other bus, is off on battery.',
        'B8. Never enable OTG mode: it would drive VBUS_IN, and with it the IN connector and the chain port, from the battery.',
        'B9. Battery level comes from the charger ADC (VBAT, IBAT) read over I2C; the four LEDs are driven by the ESP32.',
        'B10. Notes 1, 2 and 9 above describe the base board: here VMOT follows VSYS and no longer depends on a 20 V contract.',
    ]
    for i, line in enumerate(bat_notes):
        sh.text(line, 420, 455 + i * 6, 1.6 if i else 2.0)


def main():
    libs = load_libs()
    sh = Sheet(libs)
    build(sh)
    bad = sh.check()
    if bad:
        print('Nets with fewer than 2 connections:')
        for n, c in sorted(bad.items()):
            print(f'  {n}: {c}')
        sys.exit(1)
    sh.sch.to_file(OUT)
    import json
    json.dump({'parts': [dict(ref=r, value=v, lib_id=l, footprint=f, lcsc=c, dnp=d, note=sh.notes.get(r, ''))
                         for r, v, l, f, c, d in sh.parts],
               'nets': {n: [[r, p] for r, p in conn if not r.startswith('#')] for n, conn in sh.conn.items()}},
              open(os.path.join(HERE, 'netlist.json'), 'w'), indent=1)
    # BOM summary for the record
    bom = defaultdict(list)
    for ref, val, lib_id, fp, lcsc, dnp in sh.parts:
        bom[(val, fp, lcsc)].append(ref)
    with open(os.path.join(KDIR, 'bom_generated.csv'), 'w') as f:
        f.write('qty,refs,value,footprint,lcsc\n')
        for (val, fp, lcsc), refs in sorted(bom.items(), key=lambda kv: kv[1][0]):
            f.write(f'{len(refs)},"{" ".join(sorted(refs))}","{val}",{fp},{lcsc}\n')
    print(f'wrote {OUT}: {len(sh.parts)} parts, {len(sh.conn)} nets, {sh.pwr_n} power symbols, '
          f'{len(sh.sch.labels)} labels, {len(sh.sch.noConnects)} no-connects')


if __name__ == '__main__':
    main()
