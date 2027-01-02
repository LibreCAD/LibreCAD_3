// agent_smoke_test.cpp — WP0 isolated injection + Line serialize round-trip.

#include <gtest/gtest.h>

#include "agent_test_support.h"

TEST(AgentSmokeTest, PoisonedPythonPathDoesNotHideLcagent) {
    lc::agent_test::AgentSession session;
    ASSERT_EQ(session.injectAndImport(), "");
    const std::string err = session.python.runString(
        "import sys\n"
        "assert sys.flags.isolated == 1\n"
        "assert all('__librecad_python_poison__' not in p for p in sys.path)\n"
        "assert 'lcagent' in sys.modules\n"
        "assert hasattr(lcagent, 'manifest')\n",
        session.ns);
    ASSERT_EQ(err, "") << err;
}

TEST(AgentSmokeTest, LineSerializeRoundTrip) {
    lc::agent_test::AgentSession session;
    ASSERT_EQ(session.injectAndImport(), "");
    const std::string err = session.python.runString(
        "from lcagent import serialize\n"
        "layer = document.layerByName('0')\n"
        "b = lc.builder.LineBuilder()\n"
        "b.setLayer(layer)\n"
        "b.setStartPoint(lc.geo.Coordinate(0.0, 0.0))\n"
        "b.setEndPoint(lc.geo.Coordinate(3.0, 4.0))\n"
        "line = b.build()\n"
        "eb = lc.operation.EntityBuilder.new(document)\n"
        "eb.appendEntity(line)\n"
        "eb.execute()\n"
        "payload = serialize.to_json(line, document)\n"
        "assert payload['type'] == 'Line'\n"
        "assert abs(payload['end']['x'] - 3.0) < 1e-9\n"
        "payload['id'] = line.id()\n"
        "clone_doc_storage = lc.storage.StorageManagerImpl()\n"
        "clone_doc = lc.storage.DocumentImpl(clone_doc_storage)\n"
        "rebuilt = serialize.from_json(payload, document, insert=False)\n"
        "assert abs(rebuilt.start().x() - 0.0) < 1e-9\n"
        "assert abs(rebuilt.end().y() - 4.0) < 1e-9\n"
        "assert rebuilt.id() == line.id()\n",
        session.ns);
    ASSERT_EQ(err, "") << err;
}

TEST(AgentSmokeTest, StubNamesMatchManifestAndLiveSurface) {
    lc::agent_test::AgentSession session;
    ASSERT_EQ(session.injectAndImport(), "");
    const std::string err = session.python.runString(
        "import ast, os\n"
        "from lcagent.schema import manifest\n"
        "stubs = lc_stubs_dir\n"
        "assert os.path.isdir(stubs), stubs\n"
        "entity_src = open(os.path.join(stubs, 'lc_entity.pyi')).read()\n"
        "builder_src = open(os.path.join(stubs, 'lc_builder.pyi')).read()\n"
        "persist_src = open(os.path.join(stubs, 'lc_persistence.pyi')).read()\n"
        "geo_src = open(os.path.join(stubs, 'lc_geo.pyi')).read()\n"
        "entity_tree = ast.parse(entity_src)\n"
        "classes = {node.name: node for node in entity_tree.body if isinstance(node, ast.ClassDef)}\n"
        "live = manifest()\n"
        "for name in live['entities']:\n"
        "    if name == 'Hatch':\n"
        "        continue\n"
        "    assert name in classes or name in dir(lc.entity), name\n"
        "    if name in dir(lc.entity):\n"
        "        assert name in classes, name\n"
        "spline_methods = {item.name for item in classes['Spline'].body if isinstance(item, ast.FunctionDef)}\n"
        "for method in ('fitTolerance', 'startTanX', 'endTanX', 'nX'):\n"
        "    assert method in spline_methods or method in geo_src, method\n"
        "assert 'CADEntity' in classes\n"
        "cad_methods = {item.name for item in classes['CADEntity'].body if isinstance(item, ast.FunctionDef)}\n"
        "assert 'metaInfo' in cad_methods\n"
        "mtext_bases = []\n"
        "for base in classes['MText'].bases:\n"
        "    mtext_bases.append(getattr(base, 'id', None) or getattr(getattr(base, 'attr', None), '__str__', lambda: '')())\n"
        "assert 'Text' not in mtext_bases\n"
        "assert 'CADEntity' in entity_src.split('class MText', 1)[1].split(':', 1)[0]\n"
        "assert 'TextBase' in entity_src.split('class MText', 1)[1].split(':', 1)[0]\n"
        "for dim in ('DimAligned', 'DimLinear', 'DimAngular', 'DimDiametric', 'DimRadial', 'DimOrdinate'):\n"
        "    body = entity_src.split('class ' + dim, 1)[1].split('class ', 1)[0]\n"
        "    assert 'definitionPoint' in body or 'Dimension' in body.split(':', 1)[0]\n"
        "assert 'importFile' in persist_src and 'exportFile' in persist_src\n"
        "assert 'setMetaInfo' in builder_src\n"
        "for builder_name in live['builders']:\n"
        "    assert builder_name in builder_src, builder_name\n",
        session.ns);
    ASSERT_EQ(err, "") << err;
}

TEST(AgentSmokeTest, FrozenErrorAndManifestContracts) {
    lc::agent_test::AgentSession session;
    ASSERT_EQ(session.injectAndImport(), "");
    const std::string err = session.python.runString(
        "import json, os\n"
        "from lcagent.schema import manifest\n"
        "from lcagent.errors import LcNotFoundError\n"
        "fixture_dir = os.path.join(lcagent_parent, 'lcagent', 'fixtures')\n"
        "error_fixture = json.load(open(os.path.join(fixture_dir, 'error.json')))\n"
        "for key in ('code', 'type', 'message', 'data'):\n"
        "    assert key in error_fixture\n"
        "err = LcNotFoundError('Entity not found', data={'id': 42}).to_dict()\n"
        "assert err['code'] == 'LcNotFoundError'\n"
        "manifest_fixture = json.load(open(os.path.join(fixture_dir, 'manifest.json')))\n"
        "live = manifest()\n"
        "for key in manifest_fixture['requiredKeys']:\n"
        "    assert key in live, key\n"
        "for gate in manifest_fixture['requiredGates']:\n"
        "    assert gate in live['gates']\n"
        "assert live['tools'] == manifest_fixture['requiredTools']\n"
        "line = json.load(open(os.path.join(fixture_dir, 'line.json')))\n"
        "assert line['type'] == 'Line' and 'start' in line and 'end' in line\n"
        "circle = json.load(open(os.path.join(fixture_dir, 'circle.json')))\n"
        "assert circle['type'] == 'Circle' and circle['radius'] == 5.0\n"
        "rect = json.load(open(os.path.join(fixture_dir, 'rectangle_custom.json')))\n"
        "assert rect['type'] == 'CustomEntity'\n"
        "assert rect['params']['width'] == '10'\n",
        session.ns);
    ASSERT_EQ(err, "") << err;
}
