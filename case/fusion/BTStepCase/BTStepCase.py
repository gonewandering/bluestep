"""BT-Step model for Autodesk Fusion: stepper, board, rear cover, spacers and fasteners as separate components.

Run from Fusion: Utilities > Add-Ins > Scripts and Add-Ins (Shift+S) > BTStepCase > Run.
Each run opens a new design and writes to bt-step/case/exports/:
  bt-step_cover.stl, bt-step_spacer_x4.stl   printable parts
  bt-step_assembly.step, bt-step_assembly.f3d the whole model
  fusion_*.png                                pictures of the model
  fusion_build.log                            what was built, and any overlaps Fusion found

All dimensions and shapes live in btstep_model.py (same folder). Edit P there and run again.
The board comes from case/ref/bt-step_pcb.step (made by case/tools/export_pcb_step.py).

Axes: origin on the shaft axis at the motor's rear face, +Z away from the motor.
USB-C IN is on -X, OUT on +X, the motor and AUX plugs on -Y.

Development aid: if a file named `watch` exists in this folder, the script stays loaded after the first run
and rebuilds whenever the file `rebuild` in this folder is touched. Delete `watch` (or stop the script in
the Scripts and Add-Ins dialog) to end that.
"""
import importlib
import os
import sys
import threading
import time
import traceback

import adsk.core
import adsk.fusion

HERE = os.path.dirname(os.path.realpath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..', '..'))
EXPORTS = os.path.join(ROOT, 'case', 'exports')
STEP = os.path.join(ROOT, 'case', 'ref', 'bt-step_pcb.step')
LOG = os.path.join(EXPORTS, 'fusion_build.log')
WATCH_FLAG = os.path.join(HERE, 'watch')
TRIGGER = os.path.join(HERE, 'rebuild')
EVENT_ID = 'BTStepCaseRebuild'

_handlers = []
_stop = threading.Event()
_last_doc = None
_event = None


class FusionKernel:
    """btstep_model's kernel on Fusion's temporary B-Rep manager. Lengths in mm in, cm inside Fusion."""

    def __init__(self):
        self.t = adsk.fusion.TemporaryBRepManager.get()
        self.B = adsk.fusion.BooleanTypes

    @staticmethod
    def _p(v):
        return adsk.core.Point3D.create(v[0] / 10.0, v[1] / 10.0, v[2] / 10.0)

    def obox(self, c, ex, ey, lx, ly, lz):
        o = adsk.core.OrientedBoundingBox3D.create(self._p(c), adsk.core.Vector3D.create(*ex), adsk.core.Vector3D.create(*ey),
                                                   lx / 10.0, ly / 10.0, lz / 10.0)
        return self.t.createBox(o)

    def cyl(self, p0, p1, r):
        return self.t.createCylinderOrCone(self._p(p0), r / 10.0, self._p(p1), r / 10.0)

    def union(self, a, b):
        self.t.booleanOperation(a, b, self.B.UnionBooleanType)
        return a

    def cut(self, a, b):
        self.t.booleanOperation(a, b, self.B.DifferenceBooleanType)
        return a

    def common(self, a, b):
        self.t.booleanOperation(a, b, self.B.IntersectionBooleanType)
        return a


class Log:
    def __init__(self):
        os.makedirs(EXPORTS, exist_ok=True)
        self.lines = [time.strftime('%Y-%m-%d %H:%M:%S') + '  BT-Step Fusion build']

    def __call__(self, *a):
        self.lines.append(' '.join(str(x) for x in a))

    def save(self, status):
        self.lines.append('STATUS ' + status)
        with open(LOG, 'w') as f:
            f.write('\n'.join(self.lines) + '\n')


# ------------------------------------------------------------------------------------------ colours
def _base_appearance(app):
    wanted = ('Plastic - Matte (Yellow)', 'Paint - Enamel Glossy (Yellow)', 'ABS (White)', 'Plastic - Glossy (Yellow)')
    libs = app.materialLibraries
    for i in range(libs.count):
        lib = libs.item(i)
        for name in wanted:
            try:
                a = lib.appearances.itemByName(name)
            except Exception:
                a = None
            if a:
                return a
    for i in range(libs.count):                     # anything with a plain colour property
        lib = libs.item(i)
        try:
            for j in range(min(lib.appearances.count, 400)):
                a = lib.appearances.item(j)
                if a.appearanceProperties.itemByName('Color'):
                    return a
        except Exception:
            continue
    return None


def make_painter(app, design, colours, log):
    base = _base_appearance(app)
    cache = {}
    if base is None:
        log('no base appearance found: parts keep the default colour')

    def paint(body, key):
        if base is None:
            return
        try:
            if key not in cache:
                name = 'BT-Step ' + key
                ap = design.appearances.itemByName(name) or design.appearances.addByCopy(base, name)
                prop = adsk.core.ColorProperty.cast(ap.appearanceProperties.itemByName('Color'))
                r, g, b = colours[key]
                prop.value = adsk.core.Color.create(r, g, b, 255)
                cache[key] = ap
            body.appearance = cache[key]
        except Exception:
            log('colour failed for', key, traceback.format_exc().splitlines()[-1])
    return paint


# ------------------------------------------------------------------------------------------ build
def build(app, log):
    global _last_doc
    if HERE not in sys.path:
        sys.path.insert(0, HERE)
    import btstep_model as M
    importlib.reload(M)
    p, d = M.P, M.derived(M.P)
    for line in M.summary(p):
        log(line)
    for ok, m in M.checks(p, d):
        log(('PASS ' if ok else 'FAIL ') + m)

    if _last_doc is not None:
        try:
            if _last_doc.isValid and not _last_doc.isSaved:     # a copy you saved under a name is left alone
                _last_doc.close(False)
        except Exception:
            pass
        _last_doc = None

    doc = app.documents.add(adsk.core.DocumentTypes.FusionDesignDocumentType)
    _last_doc = doc
    design = adsk.fusion.Design.cast(app.activeProduct)
    design.designType = adsk.fusion.DesignTypes.DirectDesignType
    root = design.rootComponent
    paint = make_painter(app, design, M.COLOURS, log)
    K = FusionKernel()

    occs = {}

    def comp_occ(name):
        if name not in occs:
            o = root.occurrences.addNewComponent(adsk.core.Matrix3D.create())
            o.component.name = name
            occs[name] = o
        return occs[name]

    bodies = {}
    printed = {}
    t0 = time.time()
    for q in M.parts(K, p):
        occ = comp_occ(q['comp'])
        b = occ.component.bRepBodies.add(q['solid'])
        b.name = q['name']
        paint(b, q['colour'])
        bodies[q['name']] = (b, occ)
        if q['printed']:
            printed[q['name']] = b
    log(f'{len(bodies)} bodies in {len(occs)} components, {time.time() - t0:.1f} s')

    # ---- the board: STEP file from KiCad, lifted to sit on the spacers
    pcb = comp_occ('PCB')
    step_occs = []
    if os.path.exists(STEP):
        t0 = time.time()
        im = app.importManager
        opts = im.createSTEPImportOptions(STEP)
        try:
            opts.isViewFit = False
        except Exception:
            pass
        n0 = pcb.component.occurrences.count
        im.importToTarget(opts, pcb.component)
        for i in range(n0, pcb.component.occurrences.count):
            o = pcb.component.occurrences.item(i)
            m = adsk.core.Matrix3D.create()
            m.translation = adsk.core.Vector3D.create(0.0, 0.0, p['pcb_gap'] / 10.0)
            try:
                o.transform2 = m
            except Exception:
                o.transform = m
            step_occs.append(o)
        log(f'board STEP imported: {len(step_occs)} occurrence(s), {time.time() - t0:.1f} s')
    else:
        log('MISSING ' + STEP + ' (run case/tools/export_pcb_step.py); the board is not in the model')

    adsk.doEvents()

    # ---- overlaps, as Fusion sees them
    try:
        coll = adsk.core.ObjectCollection.create()
        owner = {}
        for name, (b, occ) in bodies.items():
            prox = b.createForAssemblyContext(occ)
            coll.add(prox)
            owner[name] = occ.component.name
        for o in step_occs:
            coll.add(o.createForAssemblyContext(pcb))
        inp = design.createInterferenceInput(coll)
        inp.areCoincidentFacesIncluded = False
        res = design.analyzeInterference(inp)
        hits = []
        for i in range(res.count):
            r = res.item(i)
            try:
                n1, n2 = r.entityOne.name, r.entityTwo.name
                vol = r.interferenceBody.volume * 1000.0          # cm3 -> mm3
            except Exception:
                continue
            if n1 in owner and n2 in owner and owner[n1] == owner[n2]:
                continue
            if n1 not in owner and n2 not in owner:
                continue                                            # two parts of the board file
            if vol > 0.005:
                hits.append((vol, n1, n2))
        log(f'interference check: {res.count} raw result(s), {len(hits)} between different components')
        for vol, n1, n2 in sorted(hits, reverse=True):
            log(f'  OVERLAP {vol:8.3f} mm3  {n1}  x  {n2}')
    except Exception:
        log('interference check failed:\n' + traceback.format_exc())

    # ---- pictures
    try:
        pictures(app, occs, log)
    except Exception:
        log('pictures failed:\n' + traceback.format_exc())

    # ---- files
    try:
        em = design.exportManager
        for name, fname in (('Cover', 'bt-step_cover.stl'), ('Spacer 1', 'bt-step_spacer_x4.stl')):
            o = em.createSTLExportOptions(printed[name], os.path.join(EXPORTS, fname))
            o.meshRefinement = adsk.fusion.MeshRefinementSettings.MeshRefinementHigh
            em.execute(o)
            log('wrote', fname)
        em.execute(em.createSTEPExportOptions(os.path.join(EXPORTS, 'bt-step_assembly.step'), root))
        log('wrote bt-step_assembly.step')
        try:
            em.execute(em.createFusionArchiveExportOptions(os.path.join(EXPORTS, 'bt-step_assembly.f3d'), root))
            log('wrote bt-step_assembly.f3d')
        except Exception:
            log('f3d export failed: ' + traceback.format_exc().splitlines()[-1])
    except Exception:
        log('export failed:\n' + traceback.format_exc())
    return M, p, d


def pictures(app, occs, log):
    vp = app.activeViewport
    try:
        vp.visualStyle = adsk.core.VisualStyles.ShadedWithVisibleEdgesOnlyVisualStyle
    except Exception:
        pass

    def P3(v):
        return adsk.core.Point3D.create(v[0] / 10.0, v[1] / 10.0, v[2] / 10.0)

    def shot(name, view, up=(0, 0, 1), hide=(), only=None, target=(0.0, 0.0, -12.0)):
        for n, o in occs.items():
            o.isLightBulbOn = (n not in hide) and (only is None or n in only)
        adsk.doEvents()
        cam = vp.camera
        cam.isSmoothTransition = False
        cam.cameraType = adsk.core.CameraTypes.OrthographicCameraType
        cam.target = P3(target)
        cam.eye = P3(tuple(target[i] + view[i] * 300.0 for i in range(3)))
        cam.upVector = adsk.core.Vector3D.create(*up)
        cam.isFitView = True
        vp.camera = cam
        adsk.doEvents()
        vp.fit()
        adsk.doEvents()
        vp.refresh()
        adsk.doEvents()
        path = os.path.join(EXPORTS, 'fusion_' + name + '.png')
        ok = vp.saveAsImageFile(path, 1600, 1200)
        log('picture', name, 'ok' if ok else 'FAILED')

    shot('1_back_three_quarter', (0.55, -0.75, 0.62))
    shot('2_cover_off', (0.55, -0.75, 0.62), hide=('Cover',))
    shot('3_back_face', (0.0, 0.0, 1.0), up=(0, 1, 0))
    shot('4_cover_inside', (0.45, -0.6, -0.75), only=('Cover',), target=(0.0, 0.0, 8.0))
    shot('5_other_side', (-0.6, 0.7, 0.62))
    for o in occs.values():
        o.isLightBulbOn = True
    adsk.doEvents()


def build_logged(app, interactive):
    log = Log()
    status = 'FAILED'
    msg = ''
    try:
        M, p, d = build(app, log)
        status = 'OK'
        msg = '\n'.join(M.summary(p))
    except Exception:
        log('FAILED:\n' + traceback.format_exc())
        msg = traceback.format_exc()
    log.save(status)
    if interactive:
        app.userInterface.messageBox(('BT-Step model built.\n\n' if status == 'OK' else 'BT-Step build failed.\n\n') + msg +
                                     '\n\nFiles and log: ' + EXPORTS, 'BT-Step')


# ------------------------------------------------------------------------------------------ entry points
class RebuildHandler(adsk.core.CustomEventHandler):
    def notify(self, args):
        try:
            if adsk.core.CustomEventArgs.cast(args).additionalInfo == 'quit':
                adsk.terminate()                    # `watch` was deleted: unload the script
                return
            build_logged(adsk.core.Application.get(), False)
        except Exception:
            pass


def _watch(app):
    def mtime():
        try:
            return os.path.getmtime(TRIGGER)
        except OSError:
            return 0.0
    last = mtime()
    while not _stop.wait(1.0):
        if not os.path.exists(WATCH_FLAG):
            app.fireCustomEvent(EVENT_ID, 'quit')
            break
        m = mtime()
        if m != last:
            last = m
            app.fireCustomEvent(EVENT_ID, '')


def run(context):
    global _event
    app = adsk.core.Application.get()
    watching = os.path.exists(WATCH_FLAG)
    build_logged(app, not watching)
    if watching:
        try:
            _stop.clear()
            _event = app.registerCustomEvent(EVENT_ID)
            h = RebuildHandler()
            _event.add(h)
            _handlers.append(h)
            threading.Thread(target=_watch, args=(app,), daemon=True).start()
            adsk.autoTerminate(False)
        except Exception:
            app.userInterface.messageBox('BT-Step watch mode failed:\n' + traceback.format_exc())


def stop(context):
    _stop.set()
    try:
        app = adsk.core.Application.get()
        if _event and _handlers:
            _event.remove(_handlers[0])
        app.unregisterCustomEvent(EVENT_ID)
    except Exception:
        pass
