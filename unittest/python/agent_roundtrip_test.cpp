// agent_roundtrip_test.cpp — WP2/WP3 JSON round-trip for the v1 entity set.

#include <gtest/gtest.h>

#include "agent_test_support.h"

#include <cad/storage/documentlist.h>

TEST(AgentRoundtripTest, CreatableTypesPreserveGeometryAndIds) {
    lc::agent_test::AgentSession session;
    ASSERT_EQ(session.injectAndImport(), "");
    const std::string script = R"PY(
import math
from lcagent.serialize import from_json, to_json
from lcagent.document import snapshot, restore, DocumentView

layer = document.layerByName('0')

def insert(entity):
    eb = lc.operation.EntityBuilder.new(document)
    eb.appendEntity(entity)
    eb.execute()
    return entity

def line():
    b = lc.builder.LineBuilder(); b.setLayer(layer)
    b.setStartPoint(lc.geo.Coordinate(0.0, 0.0)); b.setEndPoint(lc.geo.Coordinate(3.0, 4.0))
    return b.build()

def circle():
    b = lc.builder.CircleBuilder(); b.setLayer(layer)
    b.setCenter(lc.geo.Coordinate(1.0, 2.0)); b.setRadius(5.0)
    return b.build()

def arc():
    b = lc.builder.ArcBuilder(); b.setLayer(layer)
    b.setCenter(lc.geo.Coordinate(0.0, 0.0)); b.setRadius(2.0)
    b.setStartAngle(0.0); b.setEndAngle(math.pi); b.setIsCCW(True)
    return b.build()

def point():
    b = lc.builder.PointBuilder(); b.setLayer(layer)
    b.setCoordinate(lc.geo.Coordinate(7.0, 8.0)); return b.build()

def ellipse():
    b = lc.builder.EllipseBuilder(); b.setLayer(layer)
    b.setCenter(lc.geo.Coordinate(0.0, 0.0))
    b.setMajorPoint(lc.geo.Coordinate(4.0, 0.0))
    b.setMinorRadius(2.0); b.setStartAngle(0.0); b.setEndAngle(2*math.pi)
    return b.build()

def lwpolyline():
    b = lc.builder.LWPolylineBuilder(); b.setLayer(layer)
    b.addLineVertex(lc.geo.Coordinate(0.0, 0.0))
    b.addLineVertex(lc.geo.Coordinate(1.0, 0.0))
    b.addLineVertex(lc.geo.Coordinate(1.0, 1.0))
    return b.build()

def spline():
    b = lc.builder.SplineBuilder(); b.setLayer(layer)
    b.setDegree(3)
    b.setControlPoints([
        lc.geo.Coordinate(0.0, 0.0), lc.geo.Coordinate(1.0, 1.0),
        lc.geo.Coordinate(2.0, 0.0), lc.geo.Coordinate(3.0, 1.0)])
    return b.build()

def text():
    b = lc.builder.TextBuilder(); b.setLayer(layer)
    b.setInsertionPoint(lc.geo.Coordinate(1.0, 1.0))
    b.setTextValue('abc'); b.setHeight(2.0); return b.build()

def mtext():
    b = lc.builder.MTextBuilder(); b.setLayer(layer)
    b.setInsertionPoint(lc.geo.Coordinate(2.0, 2.0))
    b.setTextValue('mtext'); b.setHeight(1.5); return b.build()

def dim_aligned():
    b = lc.builder.DimAlignedBuilder(); b.setLayer(layer)
    b.setDefinitionPoint(lc.geo.Coordinate(0.0, 2.0))
    b.setDefinitionPoint2(lc.geo.Coordinate(0.0, 0.0))
    b.setDefinitionPoint3(lc.geo.Coordinate(4.0, 0.0))
    b.setMiddleOfText(lc.geo.Coordinate(2.0, 2.0))
    return b.build()

def dim_linear():
    b = lc.builder.DimLinearBuilder(); b.setLayer(layer)
    b.setDefinitionPoint(lc.geo.Coordinate(0.0, 2.0))
    b.setDefinitionPoint2(lc.geo.Coordinate(0.0, 0.0))
    b.setDefinitionPoint3(lc.geo.Coordinate(4.0, 0.0))
    b.setMiddleOfText(lc.geo.Coordinate(2.0, 2.0))
    b.setAngle(0.0); return b.build()

def dim_angular():
    b = lc.builder.DimAngularBuilder(); b.setLayer(layer)
    b.setDefinitionPoint(lc.geo.Coordinate(1.0, 1.0))
    b.setMiddleOfText(lc.geo.Coordinate(1.5, 1.5))
    b.setDefLine11(lc.geo.Coordinate(0.0, 0.0)); b.setDefLine12(lc.geo.Coordinate(2.0, 0.0))
    b.setDefLine21(lc.geo.Coordinate(0.0, 0.0)); b.setDefLine22(lc.geo.Coordinate(0.0, 2.0))
    return b.build()

def dim_diametric():
    b = lc.builder.DimDiametricBuilder(); b.setLayer(layer)
    b.setDefinitionPoint(lc.geo.Coordinate(0.0, 0.0))
    b.setDefinitionPoint2(lc.geo.Coordinate(2.0, 0.0))
    b.setMiddleOfText(lc.geo.Coordinate(1.0, 1.0)); b.setLeader(0.5)
    return b.build()

def dim_radial():
    b = lc.builder.DimRadialBuilder(); b.setLayer(layer)
    b.setDefinitionPoint(lc.geo.Coordinate(0.0, 0.0))
    b.setDefinitionPoint2(lc.geo.Coordinate(2.0, 0.0))
    b.setMiddleOfText(lc.geo.Coordinate(1.0, 1.0)); b.setLeader(0.5)
    return b.build()

def dim_ordinate():
    b = lc.builder.DimOrdinateBuilder(); b.setLayer(layer)
    b.setDefinitionPoint(lc.geo.Coordinate(0.0, 2.0))
    b.setFeaturePoint(lc.geo.Coordinate(3.0, 1.0))
    b.setLeaderEndPoint(lc.geo.Coordinate(4.0, 2.0))
    b.setMiddleOfText(lc.geo.Coordinate(4.0, 2.5))
    b.setXType(True)
    return b.build()

block = lc.meta.Block('agent-block', lc.geo.Coordinate(0.0, 0.0))
lc.operation.AddBlock.new(document, block).execute()

def insert_entity():
    b = lc.builder.InsertBuilder(); b.setLayer(layer)
    b.setDocument(document); b.setCoordinate(lc.geo.Coordinate(5.0, 5.0))
    b.setDisplayBlock(block); return b.build()

makers = [line, circle, arc, point, ellipse, lwpolyline, spline, text, mtext,
          dim_aligned, dim_linear, dim_angular, dim_diametric, dim_radial,
          dim_ordinate, insert_entity]
originals = [insert(maker()) for maker in makers]

# Spline reconstruction must succeed even when a spec omits flags.
spline_only = to_json(originals[6], document)
spline_only.pop('flags', None)
rebuilt_spline = from_json(spline_only, document, insert=False)
assert rebuilt_spline is not None
snap = snapshot(document)
ids = [e.id() for e in originals]
restore(snap, document)
view = DocumentView(document)
assert len(view.list_entities()) == len(originals)
for entity_id, original in zip(ids, originals):
    rebuilt = view.get_by_id(entity_id)
    before = to_json(original, document)
    after = to_json(rebuilt, document)
    assert before['type'] == after['type']
    assert before['layer'] == after['layer']
    bb1 = original.boundingBox(); bb2 = rebuilt.boundingBox()
    assert abs(bb1.minP().x() - bb2.minP().x()) < 1e-6
    assert abs(bb1.maxP().y() - bb2.maxP().y()) < 1e-6

# Image serialization is read-only and must not throw if constructed... skip
# construction because Image has no builder. Unsupported from_json:
from lcagent.errors import LcUnsupportedEntity
raised = False
try:
    from_json({'type': 'Image', 'name': 'x', 'insert': {'x':0,'y':0,'z':0}}, document)
except LcUnsupportedEntity:
    raised = True
assert raised
raised = False
try:
    from_json({'type': 'Hatch'}, document)
except LcUnsupportedEntity:
    raised = True
assert raised

from lcagent.schema import manifest
import importlib.util
live = manifest()
assert 'Line' in live['entities']
assert live['gates']['python'] is True
assert live['gates']['gui'] is (importlib.util.find_spec('lcgui') is not None)
)PY";
    const std::string err = session.python.runString(script.c_str(), session.ns);
    ASSERT_EQ(err, "") << err;
}

TEST(AgentRoundtripTest, CustomEntityStorageSerializes) {
    lc::agent_test::AgentSession session;
    ASSERT_EQ(session.injectAndImport(), "");
    const std::string script = R"PY(
from lcagent.serialize import to_json, from_json
layer = document.layerByName('0')
storage = lc.meta.CustomEntityStorage('LC Plugin', 'Rectangle',
    lc.geo.Coordinate(1.0, 2.0), {'width': '10', 'height': '5'})
lc.operation.AddBlock.new(document, storage).execute()
b = lc.builder.InsertBuilder(); b.setLayer(layer); b.setDocument(document)
b.setCoordinate(lc.geo.Coordinate(1.0, 2.0)); b.setDisplayBlock(storage)
entity = b.build()
eb = lc.operation.EntityBuilder.new(document); eb.appendEntity(entity); eb.execute()
payload = to_json(entity, document)
assert payload['type'] in ('CustomEntity', 'Insert')
assert payload['pluginName'] == 'LC Plugin'
assert payload['params']['width'] == '10'
)PY";
    ASSERT_EQ(session.python.runString(script.c_str(), session.ns), "");
}

TEST(AgentRoundtripTest, CustomEntitySessionDoesNotLeaveWaitingInserts) {
    {
        lc::agent_test::AgentSession session;
        ASSERT_EQ(session.injectAndImport(), "");
        const std::string script = R"PY(
layer = document.layerByName('0')
storage = lc.meta.CustomEntityStorage('LC Plugin', 'Rectangle',
    lc.geo.Coordinate(1.0, 2.0), {'width': '10', 'height': '5'})
lc.operation.AddBlock.new(document, storage).execute()
b = lc.builder.InsertBuilder(); b.setLayer(layer); b.setDocument(document)
b.setCoordinate(lc.geo.Coordinate(1.0, 2.0)); b.setDisplayBlock(storage)
entity = b.build()
eb = lc.operation.EntityBuilder.new(document); eb.appendEntity(entity); eb.execute()
assert len(document.waitingCustomEntities('LC Plugin')) == 1
)PY";
        ASSERT_EQ(session.python.runString(script.c_str(), session.ns), "");
    }
    EXPECT_TRUE(lc::storage::DocumentList::getInstance()
                    .waitingCustomEntities("LC Plugin")
                    .empty());
}

TEST(AgentRoundtripTest, LWPolylineAndSplinePreserveBoundGeometry) {
    lc::agent_test::AgentSession session;
    ASSERT_EQ(session.injectAndImport(), "");
    const std::string script = R"PY(
from lcagent.serialize import from_json, to_json
from lcagent.document import snapshot, restore

layer = document.layerByName('0')
builder = lc.builder.LWPolylineBuilder()
builder.setLayer(layer)
builder.setVertices([
    lc.builder.LWBuilderVertex(lc.geo.Coordinate(0.0, 0.0), 0.0, 0.0, 0.5, 0.0),
    lc.builder.LWBuilderVertex(lc.geo.Coordinate(2.0, 0.0), 0.0, 0.0, 0.0, 0.0),
    lc.builder.LWBuilderVertex(lc.geo.Coordinate(2.0, 1.0), 0.25, 0.25, 0.0, 0.0),
])
builder.setClosed(True)
builder.setConstantWidth(0.0)
builder.setElevation(0.0)
builder.setThickness(0.0)
entity = builder.build()
eb = lc.operation.EntityBuilder.new(document); eb.appendEntity(entity); eb.execute()
payload = to_json(entity, document)
assert payload['closed'] is True
assert abs(payload['vertices'][0]['bulge'] - 0.5) < 1e-9
assert abs(payload['width']) < 1e-9
assert abs(payload['elevation']) < 1e-9
assert abs(payload['thickness']) < 1e-9
rebuilt = from_json(payload, document, insert=False)
after = to_json(rebuilt, document)
assert after['closed'] is True
assert abs(after['vertices'][0]['bulge'] - 0.5) < 1e-9
assert abs(after['vertices'][2]['startWidth'] - 0.25) < 1e-9
assert abs(after['width']) < 1e-9
assert abs(after['thickness']) < 1e-9
assert abs(rebuilt.tickness()) < 1e-9

spline = lc.builder.SplineBuilder()
spline.setLayer(layer)
spline.setDegree(3)
spline.setControlPoints([
    lc.geo.Coordinate(0.0, 0.0), lc.geo.Coordinate(1.0, 1.0),
    lc.geo.Coordinate(2.0, 0.0), lc.geo.Coordinate(3.0, 1.0)])
spline.setWeights([1.0, 0.5, 0.5, 1.0])
spline_entity = spline.build()
eb = lc.operation.EntityBuilder.new(document); eb.appendEntity(spline_entity); eb.execute()
spline_payload = to_json(spline_entity, document)
assert spline_payload['weights'] == [1.0, 0.5, 0.5, 1.0]
spline_rebuilt = from_json(spline_payload, document, insert=False)
assert to_json(spline_rebuilt, document)['weights'] == [1.0, 0.5, 0.5, 1.0]

snap = snapshot(document)
restore(snap, document)
)PY";
    ASSERT_EQ(session.python.runString(script.c_str(), session.ns), "");
}

TEST(AgentRoundtripTest, HatchDrawingSnapshotsAndRestoreKeepsUnsupportedEntities) {
    lc::agent_test::AgentSession session;
    ASSERT_EQ(session.injectAndImport(), "");
#if USE_PERSISTENCE
    session.ns.set(
        "hatch_path",
        std::string(LC_UNITTEST_RES_DIR) + "/hatch/gost_glass.dxf");
    const std::string script = R"PY(
from lcagent.document import snapshot, restore
from lcagent.serialize import to_json
from lcagent.errors import LcUnsupportedEntity

imported = lc.persistence.File.importFile(document, hatch_path, lc.persistence.File.Library.LIBDXFRW)
assert imported.ok and imported.entitiesDelivered > 0
snap = snapshot(document)
unsupported = [e for e in snap['entities'] if e.get('unsupported')]
for block in snap['blocks']:
    unsupported.extend(e for e in block.get('entities') or [] if e.get('unsupported'))
assert unsupported, 'hatch fixture should expose at least one unbound entity'
assert all(item.get('readOnly') for item in unsupported)
ids = [item['id'] for item in unsupported]
restore(snap, document)
for entity_id in ids:
    kept = document.entityByID(int(entity_id))
    assert kept is not None
    payload = to_json(kept, document)
    assert payload.get('unsupported') is True
raised = False
try:
    restore({'layers': snap['layers'], 'blocks': [], 'linePatterns': [],
             'entities': [{'type': 'Hatch', 'id': 999999, 'unsupported': True}]}, document)
except LcUnsupportedEntity:
    raised = True
assert raised
)PY";
    ASSERT_EQ(session.python.runString(script.c_str(), session.ns), "");
#else
    const std::string script = R"PY(
from lcagent.document import restore
from lcagent.errors import LcUnsupportedEntity
raised = False
try:
    restore({'layers': [{'name': '0', 'frozen': False, 'color': {'r': 255, 'g': 255, 'b': 255, 'a': 255}, 'lineWidth': 1.0}],
             'blocks': [], 'linePatterns': [],
             'entities': [{'type': 'Hatch', 'id': 999999, 'unsupported': True}]}, document)
except LcUnsupportedEntity:
    raised = True
assert raised
)PY";
    ASSERT_EQ(session.python.runString(script.c_str(), session.ns), "");
#endif
}

TEST(AgentRoundtripTest, RestoreReplacesBlockChildren) {
    lc::agent_test::AgentSession session;
    ASSERT_EQ(session.injectAndImport(), "");
    const std::string script = R"PY(
from lcagent.document import snapshot, restore

layer = document.layerByName('0')
block = lc.meta.Block('REVIEW_BLOCK', lc.geo.Coordinate(0.0, 0.0))
lc.operation.AddBlock.new(document, block).execute()

def add_block_line(x2):
    b = lc.builder.LineBuilder(); b.setLayer(layer); b.setBlock(block)
    b.setStartPoint(lc.geo.Coordinate(0.0, 0.0)); b.setEndPoint(lc.geo.Coordinate(x2, 0.0))
    entity = b.build()
    eb = lc.operation.EntityBuilder.new(document); eb.appendEntity(entity); eb.execute()
    return entity

original = add_block_line(1.0)
snap = snapshot(document)
add_block_line(4.0)
children = [e for e in document.entitiesByBlock(block).asVector(32767)
            if e.block() is not None and e.block().name() == 'REVIEW_BLOCK']
assert len(children) == 2
restore(snap, document)
children = [e for e in document.entitiesByBlock(block).asVector(32767)
            if e.block() is not None and e.block().name() == 'REVIEW_BLOCK']
assert len(children) == 1
assert abs(children[0].end().x() - 1.0) < 1e-9
assert document.entityByID(original.id()) is not None
)PY";
    ASSERT_EQ(session.python.runString(script.c_str(), session.ns), "");
}

TEST(AgentRoundtripTest, SandboxRejectsSymlinkAndHardlinkEscapes) {
    lc::agent_test::AgentSession session;
    ASSERT_EQ(session.injectAndImport(), "");
    const std::string script = R"PY(
import os, tempfile
from lcagent.runtime import resolve_sandboxed_path, configure
from lcagent.errors import LcPathDenied

root = tempfile.mkdtemp(prefix='agent-root-')
outside = tempfile.mkdtemp(prefix='agent-out-')
configure(roots=[root], unrestricted=False)

target = os.path.join(outside, 'escaped.dxf')
link = os.path.join(root, 'escape.dxf')
try:
    os.symlink(target, link)
except (OSError, NotImplementedError, AttributeError):
    link = None
if link is not None:
    denied = False
    try:
        resolve_sandboxed_path(link, must_exist=False)
    except LcPathDenied:
        denied = True
    assert denied, 'dangling symlink inside --root must be denied'
    assert not os.path.exists(target)

secret = os.path.join(outside, 'secret.txt')
with open(secret, 'w') as fh:
    fh.write('secret')
hard = os.path.join(root, 'hard.txt')
try:
    os.link(secret, hard)
except OSError:
    hard = None
if hard is not None:
    denied = False
    try:
        resolve_sandboxed_path(hard, must_exist=True)
    except LcPathDenied:
        denied = True
    assert denied, 'hard link to a file outside --root must be denied'
    with open(secret, 'r') as fh:
        assert fh.read() == 'secret'
)PY";
    ASSERT_EQ(session.python.runString(script.c_str(), session.ns), "");
}

TEST(AgentRoundtripTest, FailedRestoreDoesNotMutateCustomEntityChildren) {
    lc::agent_test::AgentSession session;
    ASSERT_EQ(session.injectAndImport(), "");
    const std::string script = R"PY(
from lcagent.document import snapshot, restore
from lcagent.errors import LcUnsupportedEntity

layer = document.layerByName('0')
storage = lc.meta.CustomEntityStorage('LC Plugin', 'Rectangle',
    lc.geo.Coordinate(1.0, 2.0), {'width': '10', 'height': '5'})
lc.operation.AddBlock.new(document, storage).execute()
child = lc.builder.LineBuilder(); child.setLayer(layer); child.setBlock(storage)
child.setStartPoint(lc.geo.Coordinate(0.0, 0.0)); child.setEndPoint(lc.geo.Coordinate(1.0, 0.0))
child_ent = child.build()
eb = lc.operation.EntityBuilder.new(document); eb.appendEntity(child_ent); eb.execute()
ins = lc.builder.InsertBuilder(); ins.setLayer(layer); ins.setDocument(document)
ins.setCoordinate(lc.geo.Coordinate(1.0, 2.0)); ins.setDisplayBlock(storage)
ins_ent = ins.build()
eb = lc.operation.EntityBuilder.new(document); eb.appendEntity(ins_ent); eb.execute()

snap = snapshot(document)
extra = lc.builder.LineBuilder(); extra.setLayer(layer)
extra.setStartPoint(lc.geo.Coordinate(0.0, 1.0)); extra.setEndPoint(lc.geo.Coordinate(2.0, 1.0))
extra_ent = extra.build()
eb = lc.operation.EntityBuilder.new(document); eb.appendEntity(extra_ent); eb.execute()
before_model = sorted(int(e.id()) for e in document.entityContainer().asVector(32767))
before_child = [e for e in document.entitiesByBlock(storage).asVector(32767)
                if e.block() is not None and e.block().name() == storage.name()]
assert len(before_child) == 1
child_id = int(before_child[0].id())
child_end = float(before_child[0].end().x())

bad = dict(snap)
bad['entities'] = list(snap['entities']) + [{'type': 'Hatch', 'id': 424242, 'unsupported': True}]
raised = False
try:
    restore(bad, document)
except LcUnsupportedEntity:
    raised = True
assert raised
after_model = sorted(int(e.id()) for e in document.entityContainer().asVector(32767))
assert after_model == before_model
kept = document.entityByID(child_id)
assert kept is not None
assert abs(float(kept.end().x()) - child_end) < 1e-9
assert document.entityByID(int(extra_ent.id())) is not None

restore(snap, document)
children = [e for e in document.entitiesByBlock(storage).asVector(32767)
            if e.block() is not None and e.block().name() == storage.name()]
assert len(children) == 1
assert document.entityByID(int(extra_ent.id())) is None
)PY";
    ASSERT_EQ(session.python.runString(script.c_str(), session.ns), "");
}

TEST(AgentRoundtripTest, FailedRestoreDoesNotCreateMetaOrKeepForeignIds) {
    lc::agent_test::AgentSession session;
    ASSERT_EQ(session.injectAndImport(), "");
    const std::string script = R"PY(
from lcagent.document import snapshot, restore
from lcagent.errors import LcUnsupportedEntity
from lcagent.serialize import to_json

layer = document.layerByName('0')
b = lc.builder.LineBuilder(); b.setLayer(layer)
b.setStartPoint(lc.geo.Coordinate(0.0, 0.0)); b.setEndPoint(lc.geo.Coordinate(1.0, 0.0))
line = b.build()
eb = lc.operation.EntityBuilder.new(document); eb.appendEntity(line); eb.execute()
before = snapshot(document)

raised = False
try:
    restore({
        'layers': list(before['layers']) + [{'name': 'REVIEW_NEW_LAYER', 'frozen': False, 'color': {'r': 1, 'g': 2, 'b': 3, 'a': 255}, 'lineWidth': 1.0}],
        'blocks': list(before['blocks']) + [{'name': 'REVIEW_NEW_BLOCK', 'base': {'x': 0, 'y': 0, 'z': 0}, 'entities': []}],
        'linePatterns': list(before['linePatterns']) + [{'name': 'REVIEW_NEW_PATTERN', 'description': '', 'path': [1.0, -1.0]}],
        'entities': [{'type': 'Hatch', 'id': 424242, 'unsupported': True}],
    }, document)
except LcUnsupportedEntity:
    raised = True
assert raised
after = snapshot(document)
assert not any(item['name'] == 'REVIEW_NEW_LAYER' for item in after['layers'])
assert not any(item['name'] == 'REVIEW_NEW_BLOCK' for item in after['blocks'])
assert not any(item['name'] == 'REVIEW_NEW_PATTERN' for item in after['linePatterns'])
assert document.entityByID(int(line.id())) is not None

raised = False
try:
    keep = dict(before)
    keep['entities'] = [{'type': 'Hatch', 'id': int(line.id()), 'unsupported': True}]
    restore(keep, document)
except LcUnsupportedEntity:
    raised = True
assert raised
assert document.entityByID(int(line.id())) is not None
assert to_json(document.entityByID(int(line.id())), document)['type'] == 'Line'
)PY";
    ASSERT_EQ(session.python.runString(script.c_str(), session.ns), "");
}

TEST(AgentRoundtripTest, RestorePreservesLayerLinePatternAndIsUndoable) {
    lc::agent_test::AgentSession session;
    ASSERT_EQ(session.injectAndImport(), "");
    const std::string script = R"PY(
from lcagent.document import snapshot, restore

pat = lc.builder.LinePatternBuilder()
pat.setName('DASHED'); pat.setDescription('dash'); pat.addElement(1.0); pat.addElement(-1.0)
pattern = pat.build()
lc.operation.AddLinePattern.new(document, pattern).execute()
layer = lc.meta.Layer('L1', lc.meta.MetaLineWidthByValue(1.0), lc.Color(255,255,255,255), pattern, False)
lc.operation.AddLayer.new(document, layer).execute()
snap = snapshot(document)
fresh = lc.storage.DocumentImpl(lc.storage.StorageManagerImpl())
restore(snap, fresh)
restored = fresh.layerByName('L1')
assert restored is not None
assert restored.linePattern() is not None
assert restored.linePattern().name() == 'DASHED'

before_layers = sorted(item.name() for item in document.allLayers().values()) if isinstance(document.allLayers(), dict) else sorted(item.name() for item in document.allLayers())
target = lc.storage.DocumentImpl(lc.storage.StorageManagerImpl())
# Seed the same undo manager path used by the host session.
from lcagent.runtime import configure, current_undo_manager
restore({
    'layers': [{'name': '0', 'frozen': False, 'color': {'r': 255, 'g': 255, 'b': 255, 'a': 255}, 'lineWidth': 1.0},
               {'name': 'UNDO_LAYER', 'frozen': False, 'color': {'r': 255, 'g': 255, 'b': 255, 'a': 255}, 'lineWidth': 1.0}],
    'blocks': [], 'linePatterns': [], 'entities': []
}, document)
assert document.layerByName('UNDO_LAYER') is not None
undo_manager.undo()
assert document.layerByName('UNDO_LAYER') is None
)PY";
    ASSERT_EQ(session.python.runString(script.c_str(), session.ns), "");
}

TEST(AgentRoundtripTest, MTextAndLWPolylinePreserveBoundFields) {
    lc::agent_test::AgentSession session;
    ASSERT_EQ(session.injectAndImport(), "");
    const std::string script = R"PY(
from lcagent.serialize import from_json, to_json

layer = document.layerByName('0')
m = lc.builder.MTextBuilder(); m.setLayer(layer)
m.setInsertionPoint(lc.geo.Coordinate(0.0, 0.0)); m.setTextValue('hi'); m.setHeight(1.0)
m.setWidth(12.0)
m.setMTextDrawingDirection(lc.builder.TextConst.MTextDrawingDirection.TopToBottom)
ment = m.build()
eb = lc.operation.EntityBuilder.new(document); eb.appendEntity(ment); eb.execute()
payload = to_json(ment, document)
assert abs(payload['width'] - 12.0) < 1e-9
assert payload['mtextDrawingDirection'] == int(lc.builder.TextConst.MTextDrawingDirection.TopToBottom)
rebuilt = from_json(payload, document, insert=False)
assert abs(rebuilt.width() - 12.0) < 1e-9
assert int(rebuilt.drawingDirection()) == payload['mtextDrawingDirection']

poly = lc.builder.LWPolylineBuilder(); poly.setLayer(layer)
poly.setVertices([
    lc.builder.LWBuilderVertex(lc.geo.Coordinate(0.0, 0.0), 0.0),
    lc.builder.LWBuilderVertex(lc.geo.Coordinate(1.0, 0.0), 0.0)])
poly.setExtrusionDirection(lc.geo.Coordinate(0.0, 1.0, 0.0))
pent = poly.build()
eb = lc.operation.EntityBuilder.new(document); eb.appendEntity(pent); eb.execute()
pp = to_json(pent, document)
assert abs(pp['extrusionDirection']['y'] - 1.0) < 1e-9
prebuilt = from_json(pp, document, insert=False)
assert abs(prebuilt.extrusionDirection().y() - 1.0) < 1e-9
)PY";
    ASSERT_EQ(session.python.runString(script.c_str(), session.ns), "");
}

TEST(AgentRoundtripTest, SaveFailureAndBlockChildLookup) {
    lc::agent_test::AgentSession session;
    ASSERT_EQ(session.injectAndImport(), "");
#if USE_PERSISTENCE
    const std::string script = R"PY(
import os, tempfile
from lcagent.errors import LcOperationError
from lcagent.runtime import configure
from lcagent.tools import tool_save_document, tool_query_entities, tool_get_entity
from lcagent.mcp_stdio import handle_request

layer = document.layerByName('0')
block = lc.meta.Block('LOOKUP_BLOCK', lc.geo.Coordinate(0.0, 0.0))
lc.operation.AddBlock.new(document, block).execute()
b = lc.builder.LineBuilder(); b.setLayer(layer); b.setBlock(block)
b.setStartPoint(lc.geo.Coordinate(0.0, 0.0)); b.setEndPoint(lc.geo.Coordinate(2.0, 0.0))
child = b.build()
eb = lc.operation.EntityBuilder.new(document); eb.appendEntity(child); eb.execute()
found = tool_get_entity({'id': int(child.id())})
assert found['id'] == int(child.id())
queried = tool_query_entities({'id': int(child.id())})
assert queried['count'] == 1
resource = handle_request({'jsonrpc': '2.0', 'id': 1, 'method': 'resources/read', 'params': {'uri': 'lcagent://entity/%d' % int(child.id())}})
assert 'error' not in resource
missing = handle_request({'jsonrpc': '2.0', 'id': 2, 'method': 'resources/read', 'params': {'uri': 'lcagent://entity/999999'}})
assert missing['error']['data']['code'] == 'LcNotFoundError'
assert 'traceback' not in missing['error']['data'].get('data', {})

root = tempfile.mkdtemp(prefix='agent-save-')
configure(document=document, undo_manager=undo_manager, roots=[root], unrestricted=False)
raised = False
try:
    tool_save_document({'path': os.path.join(root, 'missing-dir', 'out.dxf')})
except LcOperationError:
    raised = True
assert raised
)PY";
#else
    const std::string script = R"PY(
from lcagent.tools import tool_query_entities, tool_get_entity
from lcagent.mcp_stdio import handle_request

layer = document.layerByName('0')
block = lc.meta.Block('LOOKUP_BLOCK', lc.geo.Coordinate(0.0, 0.0))
lc.operation.AddBlock.new(document, block).execute()
b = lc.builder.LineBuilder(); b.setLayer(layer); b.setBlock(block)
b.setStartPoint(lc.geo.Coordinate(0.0, 0.0)); b.setEndPoint(lc.geo.Coordinate(2.0, 0.0))
child = b.build()
eb = lc.operation.EntityBuilder.new(document); eb.appendEntity(child); eb.execute()
found = tool_get_entity({'id': int(child.id())})
assert found['id'] == int(child.id())
queried = tool_query_entities({'id': int(child.id())})
assert queried['count'] == 1
resource = handle_request({'jsonrpc': '2.0', 'id': 1, 'method': 'resources/read', 'params': {'uri': 'lcagent://entity/%d' % int(child.id())}})
assert 'error' not in resource
missing = handle_request({'jsonrpc': '2.0', 'id': 2, 'method': 'resources/read', 'params': {'uri': 'lcagent://entity/999999'}})
assert missing['error']['data']['code'] == 'LcNotFoundError'
assert 'traceback' not in missing['error']['data'].get('data', {})
)PY";
#endif
    ASSERT_EQ(session.python.runString(script.c_str(), session.ns), "");
}

TEST(AgentRoundtripTest, InitializeReturnsSupportedProtocolVersion) {
    lc::agent_test::AgentSession session;
    ASSERT_EQ(session.injectAndImport(), "");
    const std::string script = R"PY(
from lcagent.mcp_stdio import _initialize
from lcagent.schema import PROTOCOL_VERSION
assert _initialize({'protocolVersion': '1999-01-01'})['protocolVersion'] == PROTOCOL_VERSION
assert _initialize({'protocolVersion': PROTOCOL_VERSION})['protocolVersion'] == PROTOCOL_VERSION
)PY";
    ASSERT_EQ(session.python.runString(script.c_str(), session.ns), "");
}
