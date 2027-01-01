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
